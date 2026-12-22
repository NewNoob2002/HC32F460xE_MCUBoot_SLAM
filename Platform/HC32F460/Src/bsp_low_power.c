#include "bsp_low_power.h"

#include "bsp_board_config.h"
#include "bsp_isr.h"
#include "bsp_log_uart.h"
#include "bsp_low_power_timing.h"
#include "bsp_status_led.h"
#include "bsp_timebase.h"
#include "hc32_ll.h"
#include "system_hc32f460.h"

#define BUTTON_PORT       GPIO_PORT_A
#define BUTTON_PIN        GPIO_PIN_08

#define BUTTON_IRQ        INT004_IRQn
#define PG_IRQ            INT005_IRQn
#define WKTM_IRQ          INT006_IRQn
#define TMR0_IRQ          INT007_IRQn

/* Timer0_1 A keeps counting in Stop (RM Table 5-5, §22.3.1.2 and §22.5.3). */
#define TMR0_LRC_DIV64    (TMR0_BCONR_SYNSA | (6UL << TMR0_BCONR_CKDIVA_POS))
#define TMR0_XTAL32_DIV64 (TMR0_LRC_DIV64 | TMR0_BCONR_ASYNCLKA)
/* Round up three asynchronous count clocks at the selected source's minimum frequency (RM §22.6). */
#define TMR0_SYNC_US(hz)  ((3UL * STOP_TMR0_DIV * 1000000UL + (hz) - 1UL) / (hz))

/* Datasheet Rev1.5 Table 3-32 gives a typical 2 s startup. Poll so the App can feed the watchdog. */
#define XTAL32_SETTLE_MS  2000U
#define XTAL32_TIMEOUT_MS 2500U

#define SRAM_NMI_FLAGS    (NMI_SRC_SRAM_PARITY | NMI_SRC_SRAM_ECC)
#define SRAM_PARITY_FLAGS (SRAM_FLAG_SRAM12_PYERR | SRAM_FLAG_SRAMH_PYERR | SRAM_FLAG_SRAMR_PYERR)
#define SRAM_ECC_FLAGS    (SRAM_FLAG_SRAM3_1ERR | SRAM_FLAG_SRAM3_2ERR)

_Static_assert(STOP_WKTM_MAX_COUNT == PWC_WKTCR_WKTMCMP, "WKTM compare width");
_Static_assert(XTAL32_MAX_SLEEP_MS >= BSP_LOW_POWER_MAX_SLEEP_MS, "LRC bound must work with either Stop clock");
_Static_assert(XTAL32_MAX_SLEEP_MS* STOP_TIMER_NOMINAL_HZ / (1000UL * STOP_TMR0_DIV) <= UINT16_MAX,
               "Timer0 compare width");
/* Account for the slowest LRC, the watchdog feed interval and 1000 ms of awake margin. */
_Static_assert(BSP_LOW_POWER_MAX_SLEEP_MS* STOP_TIMER_NOMINAL_HZ
                       + (BOOT_EXTERNAL_WATCHDOG_INTERVAL_MS + 1000UL) * LRC_MIN_HZ
                   < BOOT_EXTERNAL_WATCHDOG_DEADLINE_MS * LRC_MIN_HZ,
               "LRC Stop interval watchdog margin");
_Static_assert(XTAL32_MAX_SLEEP_MS* STOP_TIMER_NOMINAL_HZ
                       + (BOOT_EXTERNAL_WATCHDOG_INTERVAL_MS + 1000UL) * XTAL32_MIN_HZ
                   < BOOT_EXTERNAL_WATCHDOG_DEADLINE_MS * XTAL32_MIN_HZ,
               "XTAL32 Stop interval watchdog margin");

static bool g_ready;
static bool g_xtal32_pending;
static bool g_xtal32_active;
static uint32_t g_xtal32_started_ms;
static volatile uint32_t g_wake_reasons;
static uint32_t g_last_sleep_ms;
static uint32_t g_sram_check_errors;
static bsp_stop_fail_cause_t g_last_fail_cause;

/** Clears the SRAM controller before acknowledging the corresponding INTC flags. */
static void clear_sram_check(uint32_t cksr_flags, uint32_t nmi_flags) {
    if (cksr_flags != 0U) {
        /* Change only CKPR so the SRAM wait-cycle register keeps its protection state. */
        const bool locked = (CM_SRAMC->CKPR & SRAMC_CKPR_CKPRC) == 0U;
        if (locked)
            CM_SRAMC->CKPR = SRAM_REG_UNLOCK_KEY;
        SRAM_ClearStatus(cksr_flags);
        if (locked)
            CM_SRAMC->CKPR = SRAM_REG_LOCK_KEY;
    }
    if (nmi_flags != 0U)
        NMI_ClearNmiStatus(nmi_flags);
}

uint32_t bsp_low_power_capture_sram_check(void) {
    const uint32_t cksr = CM_SRAMC->CKSR;
    const uint32_t nmi_flags = CM_INTC->NMIFR & SRAM_NMI_FLAGS;
    clear_sram_check(cksr & SRAM_FLAG_ALL, nmi_flags);
    return cksr;
}

/** Counts and acknowledges stale SRAM flags while preserving pending enabled NMI sources. */
static void clear_stale_sram_check(void) {
    const uint32_t enabled = CM_INTC->NMIENR;
    const uint32_t cksr = CM_SRAMC->CKSR;
    const uint32_t nmi_flags = CM_INTC->NMIFR & SRAM_NMI_FLAGS & ~enabled;
    uint32_t cksr_flags = 0U;
    if ((enabled & NMI_SRC_SRAM_PARITY) == 0U)
        cksr_flags |= cksr & SRAM_PARITY_FLAGS;
    if ((enabled & NMI_SRC_SRAM_ECC) == 0U)
        cksr_flags |= cksr & SRAM_ECC_FLAGS;
    if (cksr_flags != 0U || nmi_flags != 0U) {
        ++g_sram_check_errors;
        clear_sram_check(cksr_flags, nmi_flags);
    }
}

/** Record the PA8 falling edge and acknowledge EIRQ8. */
static void button_irq(void) {
    g_wake_reasons |= BSP_WAKE_BUTTON;
    EXTINT_ClearExtIntStatus(EXTINT_CH08);
}

/** Record the PA5 rising edge and acknowledge EIRQ5. */
static void pg_irq(void) {
    g_wake_reasons |= BSP_WAKE_POWER_GOOD;
    EXTINT_ClearExtIntStatus(EXTINT_CH05);
}

/** Record and acknowledge the short-interval timer match. */
static void wktm_irq(void) {
    g_wake_reasons |= BSP_WAKE_TIMER;
    PWC_WKT_ClearStatus();
}

/** Record and acknowledge the long-interval timer match, preserving the channel B flag. */
static void timer0_irq(void) {
    g_wake_reasons |= BSP_WAKE_TIMER;
    CM_TMR0_1->STFLR = TMR0_STFLR_CMFB;
}

static const stc_irq_signin_config_t g_wake_irqs[] = {
    {.enIRQn = BUTTON_IRQ, .enIntSrc = INT_SRC_PORT_EIRQ8, .pfnCallback = button_irq},
    {.enIRQn = PG_IRQ, .enIntSrc = INT_SRC_PORT_EIRQ5, .pfnCallback = pg_irq},
    {.enIRQn = WKTM_IRQ, .enIntSrc = INT_SRC_WKTM_PRD, .pfnCallback = wktm_irq},
    {.enIRQn = TMR0_IRQ, .enIntSrc = INT_SRC_TMR0_1_CMP_A, .pfnCallback = timer0_irq},
};

/** Starts XTAL32 and prepares FCM to count 8 MHz XTAL ticks over 128 XTAL32 periods (RM §4.10.1). */
static bool start_xtal32_probe(void) {
    const stc_clock_xtal32_init_t crystal = {
        .u8State = CLK_XTAL32_ON,
        .u8Drv = CLK_XTAL32_DRV_MID,
        .u8Filter = CLK_XTAL32_FILTER_ALL_MD,
    };
    GPIO_AnalogCmd(BSP_XTAL32_PORT, BSP_XTAL32_PINS, ENABLE);
    /* RM §4.5.3 and §4.11.6–8. V1.1 uses 5 pF loads, with the 3 us filter active in Stop. */
    PWC_XTAL32_PowerCmd(ENABLE);
    if (CLK_Xtal32Cmd(DISABLE) != LL_OK || CLK_Xtal32Init(&crystal) != LL_OK)
        return false;
    g_xtal32_started_ms = bsp_millis();

    const stc_fcm_init_t fcm = {
        .u16LowerLimit = 0U,
        .u16UpperLimit = UINT16_MAX,
        .u32TargetClock = FCM_TARGET_CLK_XTAL,
        .u32TargetClockDiv = FCM_TARGET_CLK_DIV1,
        .u32ExtRefClockEnable = FCM_EXT_REF_OFF,
        .u32RefClockEdge = FCM_REF_CLK_RISING,
        .u32DigitalFilter = FCM_DIG_FILTER_OFF,
        .u32RefClock = FCM_REF_CLK_XTAL32,
        .u32RefClockDiv = FCM_REF_CLK_DIV128,
        .u32ExceptionType = FCM_EXP_TYPE_INT,
    };
    FCG_Fcg0PeriphClockCmd(FCG0_PERIPH_FCM, ENABLE);
    if (FCM_Init(CM_FCM, &fcm) == LL_OK)
        return true;

    FCG_Fcg0PeriphClockCmd(FCG0_PERIPH_FCM, DISABLE);
    (void)CLK_Xtal32Cmd(DISABLE);
    return false;
}

/** Selects the source for both wake timers while they are stopped and PWC is unlocked. */
static void configure_stop_clock(void) {
    PWC_WKT_Config(g_xtal32_active ? PWC_WKT_CLK_SRC_XTAL32 : PWC_WKT_CLK_SRC_LRC, STOP_WKTM_MAX_COUNT);
    /* RM §22.6 requires selecting the source before enabling asynchronous count mode. */
    CM_TMR0_1->BCONR = g_xtal32_active ? TMR0_BCONR_ASYNCLKA : 0U;
    CM_TMR0_1->BCONR = g_xtal32_active ? TMR0_XTAL32_DIV64 : TMR0_LRC_DIV64;
}

bool bsp_low_power_init(void) {
    if (g_ready)
        return true;

    stc_gpio_init_t gpio;
    stc_extint_init_t eirq;
    if (GPIO_StructInit(&gpio) != LL_OK || EXTINT_StructInit(&eirq) != LL_OK)
        return false;
    gpio.u16PinDir = PIN_DIR_IN;
    gpio.u16PullUp = PIN_PU_ON;
#if !defined(BSP_I2C2_V10_PINS)
    if (GPIO_Init(BUTTON_PORT, BUTTON_PIN, &gpio) != LL_OK)
        return false;
#endif

    /* RM §5.4.3 requires the EIRQ digital filters to be off for Stop wake. */
    eirq.u32Filter = EXTINT_FILTER_OFF;
    eirq.u32Edge = EXTINT_TRIG_FALLING;
    if (EXTINT_Init(EXTINT_CH08, &eirq) != LL_OK)
        return false;
    eirq.u32Edge = EXTINT_TRIG_RISING;
    if (EXTINT_Init(EXTINT_CH05, &eirq) != LL_OK || CLK_LrcCmd(ENABLE) != LL_OK)
        return false;

    for (size_t i = 0U; i < ARRAY_SZ(g_wake_irqs); ++i) {
        if (INTC_IrqSignIn(&g_wake_irqs[i]) != LL_OK) {
            while (i > 0U)
                (void)INTC_IrqSignOut(g_wake_irqs[--i].enIRQn);
            return false;
        }
        NVIC_DisableIRQ(g_wake_irqs[i].enIRQn);
        NVIC_ClearPendingIRQ(g_wake_irqs[i].enIRQn);
        NVIC_SetPriority(g_wake_irqs[i].enIRQn, DDL_IRQ_PRIO_DEFAULT);
    }

#if !defined(BSP_I2C2_V10_PINS)
    /* PA8 carries I2C2 SDA in the V1.0 test build; its edges must not wake or press the button. */
    GPIO_ExtIntCmd(BUTTON_PORT, BUTTON_PIN, ENABLE);
#endif
    GPIO_ExtIntCmd(BSP_CHARGER_SIGNAL_PORT, BSP_CHARGER_PG_PIN, ENABLE);
    PWC_WKT_Cmd(DISABLE);
    PWC_WKT_ClearStatus();
    FCG_Fcg2PeriphClockCmd(FCG2_PERIPH_TMR0_1, ENABLE);
    g_xtal32_pending = start_xtal32_probe();
    if (!g_xtal32_pending)
        configure_stop_clock();
    g_ready = true;
    return true;
}

bool bsp_low_power_poll_clock(void) {
    if (!g_xtal32_pending)
        return g_ready;

    const uint32_t elapsed_ms = bsp_millis() - g_xtal32_started_ms;
    if (elapsed_ms < XTAL32_SETTLE_MS)
        return false;
    if (elapsed_ms < XTAL32_TIMEOUT_MS) {
        if ((CM_FCM->STR & FCM_STR_START) == 0U) {
            FCM_Cmd(CM_FCM, ENABLE);
            return false;
        }
        if (FCM_GetStatus(CM_FCM, FCM_FLAG_END) != SET)
            return false;
        g_xtal32_active = FCM_GetStatus(CM_FCM, FCM_FLAG_OVF) == RESET
                          && stop_xtal32_frequency_valid(FCM_GetCountValue(CM_FCM), XTAL_VALUE);
    }

    (void)FCM_DeInit(CM_FCM);
    const bool fcg0_locked = (CM_PWC->FCG0PC & PWC_FCG0PC_PRT0) == 0U;
    PWC_FCG0_REG_Unlock();
    FCG_Fcg0PeriphClockCmd(FCG0_PERIPH_FCM, DISABLE);
    if (fcg0_locked)
        PWC_FCG0_REG_Lock();

    const uint16_t write_protect = (uint16_t)(PWC_WRITE_ENABLE | CM_PWC->FPRC);
    PWC_REG_Unlock(PWC_UNLOCK_CODE0 | PWC_UNLOCK_CODE1);
    if (!g_xtal32_active)
        (void)CLK_Xtal32Cmd(DISABLE);
    configure_stop_clock();
    CM_PWC->FPRC = write_protect;
    g_xtal32_pending = false;
    return true;
}

bool bsp_low_power_xtal32_active(void) {
    return g_xtal32_active;
}

bool bsp_low_power_button_active(void) {
#if defined(BSP_I2C2_V10_PINS)
    return false;
#else
    return g_ready && GPIO_ReadInputPins(BUTTON_PORT, BUTTON_PIN) == PIN_RESET;
#endif
}

uint32_t bsp_low_power_last_sleep_ms(void) {
    return g_last_sleep_ms;
}

uint32_t bsp_low_power_sram_check_errors(void) {
    return g_sram_check_errors;
}

bsp_stop_fail_cause_t bsp_low_power_last_fail_cause(void) {
    return g_last_fail_cause;
}

/** Records the pre-entry failure while retaining any existing wake reason bits. */
static uint32_t stop_failed(bsp_stop_fail_cause_t cause, uint32_t wake_bits) {
    g_last_fail_cause = cause;
    return BSP_WAKE_FAILED | wake_bits;
}

/** Check levels separately from the edge flags so a held switch or present supply blocks entry. */
static uint32_t active_wake_inputs(void) {
    uint32_t reason = BSP_WAKE_NONE;
    if (bsp_low_power_button_active())
        reason |= BSP_WAKE_BUTTON;
    if (GPIO_ReadInputPins(BSP_CHARGER_SIGNAL_PORT, BSP_CHARGER_PG_PIN) == PIN_SET)
        reason |= BSP_WAKE_POWER_GOOD;
    return reason;
}

/** Latch edges while PRIMASK still prevents handlers from consuming the pending wake. */
static void collect_gpio_wake(void) {
    if (EXTINT_GetExtIntStatus(EXTINT_CH08) == SET)
        button_irq();
    if (EXTINT_GetExtIntStatus(EXTINT_CH05) == SET)
        pg_irq();
}

/** Enter Stop under PRIMASK so an IRQ pending between the final check and WFI still wakes the core. */
static void enter_stop(void) {
    const uint16_t stop_control = CM_PWC->STPMCR;
    const uint8_t power_control = CM_PWC->PWRC0;

    /* RM §5.4.3 and §5.7.19: keep MPLL and its dividers (CKSMRC=0), wait for Flash (FLNWT=0).
     * Enabled XTAL32 and LRC keep running in Stop (RM Table 5-5).
     * This preserves the 50 MHz Flash wait states and the USB clock mux (§4.11.22).
     * USBFS holds state while UPLL stops (Table 5-5). Keep its setup for the host's bus reset. */
    CM_PWC->STPMCR = (uint16_t)((stop_control & ~(PWC_STPMCR_CKSMRC | PWC_STPMCR_FLNWT)) | PWC_STPMCR_STOP);
    CM_PWC->PWRC0 = (uint8_t)(power_control & ~PWC_PWRC0_PWDN);
    __DSB();
    __WFI(); /* An attached debugger can cause an early WFI return. */
    __ISB();
    CM_PWC->STPMCR = stop_control;
    CM_PWC->PWRC0 = power_control;
}

/** Check restored clocks before normal interrupts, including USBFS, resume. */
static bool clocks_ready(bool usb_on) {
    const uint32_t stable = CLK_STB_FLAG_PLL | (usb_on ? CLK_STB_FLAG_PLLX : 0U);
    for (uint32_t i = 0U; i < 1000U; ++i) {
        if ((CM_CMU->OSCSTBSR & stable) == stable)
            return true;
        bsp_delay_us(10U);
    }
    return false;
}

/** Validate hardware prerequisites before blanking LEDs and arming Stop timers. */
static bsp_stop_fail_cause_t check_stop_prerequisites(bool usb_on) {
    /* RM §5.4.3 and §10.4.8.4. The App uses polling/FIFO transfers and leaves DMA gated. */
    const uint32_t dma_clocks = FCG0_PERIPH_DMA1 | FCG0_PERIPH_DMA2;
    if ((CM_PWC->FCG0 & dma_clocks) != dma_clocks)
        return BSP_STOP_FAIL_DMA_CLOCKS;
    if (EFM_GetStatus(EFM_FLAG_RDY) != SET)
        return BSP_STOP_FAIL_EFM_BUSY;
    if ((CM_CMU->XTALSTDCR & CLK_XTALSTD_ON) != 0U)
        return BSP_STOP_FAIL_XTAL_STOP_DETECT;
    /* HIL 2026-11-23: REPF=0x100 and SRAMH_PYERR=0x08 stayed latched with parity NMI disabled.
     * Clearing both over J-Link restored Stop. Only enabled NMI sources can wake the core. */
    if ((CM_INTC->NMIFR & CM_INTC->NMIENR) != 0U)
        return BSP_STOP_FAIL_NMI_PENDING;
    if (!clocks_ready(usb_on))
        return BSP_STOP_FAIL_CLOCKS_UNSTABLE;
    return BSP_STOP_FAIL_NONE;
}

/** Mask non-wake IRQs before Stop while preserving the caller's enabled mask. */
static void mask_stop_irqs(uint32_t* enabled_irqs, size_t count, IRQn_Type timer_irq) {
    /* RM §5.4.3 requires masking IRQs that cannot wake Stop. Preserve any unrelated pending IRQs. */
    for (size_t i = 0U; i < count; ++i) {
        enabled_irqs[i] = NVIC->ISER[i];
        NVIC->ICER[i] = UINT32_MAX;
    }
    NVIC_EnableIRQ(BUTTON_IRQ);
    NVIC_EnableIRQ(PG_IRQ);
    NVIC_EnableIRQ(timer_irq);
}

/** Disable wake-only IRQs and restore the caller's NVIC enable mask after Stop. */
static void restore_stop_irqs(const uint32_t* enabled_irqs, size_t count) {
    for (size_t i = 0U; i < ARRAY_SZ(g_wake_irqs); ++i) {
        NVIC_DisableIRQ(g_wake_irqs[i].enIRQn);
        NVIC_ClearPendingIRQ(g_wake_irqs[i].enIRQn);
    }
    for (size_t i = 0U; i < count; ++i)
        NVIC->ISER[i] = enabled_irqs[i];
}

/** Stop wake timers, collect latched wake sources, and verify restored clocks. */
static uint32_t collect_stop_wake(bool use_wktm, bool timed_out, bool usb_on, uint32_t wake_sources,
                                  uint32_t timer0_clock) {
    CM_TMR0_1->BCONR = timer0_clock;
    PWC_WKT_Cmd(DISABLE);
    collect_gpio_wake();
    if (timed_out) {
        if (use_wktm)
            wktm_irq();
        else
            timer0_irq();
    }
    INTC_WakeupSrcCmd(wake_sources, DISABLE);

    const bool clock_ok = clocks_ready(usb_on);
    uint32_t reason = g_wake_reasons;
    if (reason == BSP_WAKE_NONE || !clock_ok)
        reason |= BSP_WAKE_OTHER;
    return reason;
}

/** Advance software timebase from Timer0 and restore the status LED after Stop. */
static void finish_stop_wake(bool timed_out, uint32_t full_ms, uint32_t timer0_sync_us) {
    /* Let USB and SysTick run while the asynchronous stop write settles before reading CNTAR (RM §22.6). */
    bsp_delay_us(timer0_sync_us);
    const uint32_t elapsed_ms = stop_timer_ms(CM_TMR0_1->CNTAR, STOP_TMR0_DIV);
    g_last_sleep_ms = timed_out || elapsed_ms > full_ms ? full_ms : elapsed_ms;
    bsp_timebase_advance_ms(g_last_sleep_ms);
    const uint32_t wake_ms = bsp_millis();
    bsp_status_led_restart(wake_ms);
    bsp_status_led_blank(false, wake_ms);
}

uint32_t bsp_low_power_stop(uint32_t sleep_ms) {
    g_last_sleep_ms = 0U;
    g_last_fail_cause = BSP_STOP_FAIL_NONE;
    const uint32_t max_ms = g_xtal32_active ? XTAL32_MAX_SLEEP_MS : BSP_LOW_POWER_MAX_SLEEP_MS;
    if (!g_ready || g_xtal32_pending || sleep_ms == 0U || sleep_ms > max_ms || bsp_in_isr() || __get_PRIMASK() != 0U
        || __get_BASEPRI() != 0U)
        return stop_failed(BSP_STOP_FAIL_NOT_READY_OR_INVALID, BSP_WAKE_NONE);

    clear_stale_sram_check();

    EXTINT_ClearExtIntStatus(EXTINT_CH05 | EXTINT_CH08);
    for (size_t i = 0U; i < ARRAY_SZ(g_wake_irqs); ++i)
        NVIC_ClearPendingIRQ(g_wake_irqs[i].enIRQn);
    uint32_t reason = active_wake_inputs();
    if (reason != BSP_WAKE_NONE)
        return stop_failed(BSP_STOP_FAIL_ACTIVE_WAKE, reason);

    const bool usb_on = (CM_PWC->FCG1 & FCG1_PERIPH_USBFS) == 0U;
    const bsp_stop_fail_cause_t prereq_fail = check_stop_prerequisites(usb_on);
    if (prereq_fail != BSP_STOP_FAIL_NONE)
        return stop_failed(prereq_fail, BSP_WAKE_NONE);

    bsp_status_led_blank(true, bsp_millis());
    if (!bsp_log_uart_drain()) {
        bsp_status_led_blank(false, bsp_millis());
        return stop_failed(BSP_STOP_FAIL_UART_DRAIN, BSP_WAKE_NONE);
    }

    /* WKTM has a 12-bit compare and no count readback (RM §5.7.23). Timer0 measures early wakes and
     * supplies the compare IRQ for longer waits (RM §10.5.11). The 64 Hz WKTM path needs XTAL32/RTC (§5.4.4). */
    const uint32_t wktm_ticks = stop_timer_ticks(sleep_ms, 1U);
    const bool use_wktm = wktm_ticks <= STOP_WKTM_MAX_COUNT;
    const uint32_t timer0_ticks = stop_timer_ticks(sleep_ms, STOP_TMR0_DIV);
    const uint32_t full_ms = use_wktm ? stop_timer_ms(wktm_ticks, 1U) : stop_timer_ms(timer0_ticks, STOP_TMR0_DIV);
    const uint32_t timer0_clock = g_xtal32_active ? TMR0_XTAL32_DIV64 : TMR0_LRC_DIV64;
    const uint32_t timer0_sync_us = g_xtal32_active ? TMR0_SYNC_US(XTAL32_MIN_HZ) : TMR0_SYNC_US(LRC_MIN_HZ);
    CM_TMR0_1->CNTAR = 0U;
    CM_TMR0_1->CMPAR = use_wktm ? UINT16_MAX : timer0_ticks;
    CM_TMR0_1->STFLR = TMR0_STFLR_CMFB;
    bsp_delay_us(timer0_sync_us);

    __disable_irq();
    g_wake_reasons = BSP_WAKE_NONE;
    collect_gpio_wake();
    reason = g_wake_reasons | active_wake_inputs();
    if (reason != BSP_WAKE_NONE) {
        __enable_irq();
        bsp_status_led_blank(false, bsp_millis());
        return stop_failed(BSP_STOP_FAIL_ACTIVE_WAKE, reason);
    }

    const uint16_t write_protect = (uint16_t)(PWC_WRITE_ENABLE | CM_PWC->FPRC);
    PWC_REG_Unlock(PWC_UNLOCK_CODE1);
    const uint32_t systick_ctrl =
        SysTick->CTRL & (SysTick_CTRL_ENABLE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_CLKSOURCE_Msk);
    SysTick->CTRL = systick_ctrl & ~(SysTick_CTRL_ENABLE_Msk | SysTick_CTRL_TICKINT_Msk);
    __DSB();
    const uint32_t systick_pending = SCB->ICSR & SCB_ICSR_PENDSTSET_Msk;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;

    uint32_t enabled_irqs[(INT143_IRQn / 32U) + 1U];
    mask_stop_irqs(enabled_irqs, ARRAY_SZ(enabled_irqs), use_wktm ? WKTM_IRQ : TMR0_IRQ);
    const uint32_t wake_sources = INTC_STOP_WKUP_EXTINT_CH8 | INTC_STOP_WKUP_EXTINT_CH5
                                  | (use_wktm ? INTC_STOP_WKUP_WKTM : INTC_STOP_WKUP_TMR0_CMP);
    INTC_WakeupSrcCmd(wake_sources, ENABLE);
    if (use_wktm) {
        PWC_WKT_SetCompareValue((uint16_t)wktm_ticks);
        PWC_WKT_ClearStatus();
    }
    CM_TMR0_1->BCONR = timer0_clock | TMR0_BCONR_CSTA | (use_wktm ? 0U : TMR0_BCONR_INTENA);
    if (use_wktm)
        PWC_WKT_Cmd(ENABLE);
    enter_stop();

    /* Use the pending bit for Timer0 while its asynchronous counter is still running. */
    const bool timed_out = use_wktm ? PWC_WKT_GetStatus() == SET : NVIC_GetPendingIRQ(TMR0_IRQ) != 0U;
    reason = collect_stop_wake(use_wktm, timed_out, usb_on, wake_sources, timer0_clock);

    restore_stop_irqs(enabled_irqs, ARRAY_SZ(enabled_irqs));
    CM_PWC->FPRC = write_protect;
    SCB->ICSR = systick_pending;
    SysTick->CTRL = systick_ctrl;
    __enable_irq();

    finish_stop_wake(timed_out, full_ms, timer0_sync_us);
    return reason;
}
