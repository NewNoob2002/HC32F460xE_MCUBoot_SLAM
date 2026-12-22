#ifndef BSP_LOW_POWER_H
#define BSP_LOW_POWER_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/* Wake reason bit mask; several bits may be set at once. */
enum {
    BSP_WAKE_NONE = 0U,
    BSP_WAKE_TIMER = 1U << 0,      /* WKTM or Timer0 compare matched. */
    BSP_WAKE_BUTTON = 1U << 1,     /* PA8 test switch closed (falling edge, active low). */
    BSP_WAKE_POWER_GOOD = 1U << 2, /* PA5 PG rising edge: external input power attached. */
    BSP_WAKE_OTHER = 1U << 3,      /* Another enabled interrupt, or the source could not be identified. */
    BSP_WAKE_FAILED = 1U << 7,     /* A pre-entry check prevented Stop. */
};

typedef enum {
    BSP_STOP_FAIL_NONE = 0,
    BSP_STOP_FAIL_NOT_READY_OR_INVALID,
    BSP_STOP_FAIL_ACTIVE_WAKE,
    BSP_STOP_FAIL_DMA_CLOCKS,
    BSP_STOP_FAIL_EFM_BUSY,
    BSP_STOP_FAIL_XTAL_STOP_DETECT,
    BSP_STOP_FAIL_NMI_PENDING,
    BSP_STOP_FAIL_CLOCKS_UNSTABLE,
    BSP_STOP_FAIL_UART_DRAIN,
} bsp_stop_fail_cause_t;

/* Largest nominal Stop interval within the TPL5010 deadline at minimum LRC, including the feed and awake margins. */
#define BSP_LOW_POWER_MAX_SLEEP_MS 47600UL

/** Captures CKSR and clears latched SRAM check and SRAM NMI flags at application startup. */
uint32_t bsp_low_power_capture_sram_check(void);

/* Configures PA8 falling-edge wake with a pull-up, PA5 rising-edge wake, and starts the XTAL32 probe.
 * Call after bsp_charger_signals_init() and bsp_timebase_init(), with write protection unlocked. */
bool bsp_low_power_init(void);

/** Poll during awake startup. Returns true when Timer0 and WKTM have a selected clock and Stop is ready. */
bool bsp_low_power_poll_clock(void);

/** Returns true when the verified XTAL32 is selected for Stop timing. */
bool bsp_low_power_xtal32_active(void);

/* True while PA8 reads low (switch closed). False before initialisation. */
bool bsp_low_power_button_active(void);

/* Blanks the status LEDs and enters Stop for 1..BSP_LOW_POWER_MAX_SLEEP_MS on LRC, or up to 55400 ms on XTAL32.
 * Restores the pre-sleep clock and LED output and advances bsp_millis() from elapsed ticks at nominal 32768 Hz.
 * The caller is responsible for feeding the external watchdog. */
uint32_t bsp_low_power_stop(uint32_t sleep_ms);

/* Duration of the last bsp_low_power_stop(), in milliseconds at the nominal timer frequency. */
uint32_t bsp_low_power_last_sleep_ms(void);

/** Returns the number of valid Stop attempts that observed disabled SRAM check flags. */
uint32_t bsp_low_power_sram_check_errors(void);

/** Returns the first failing pre-entry check from the most recent Stop attempt. */
bsp_stop_fail_cause_t bsp_low_power_last_fail_cause(void);

#ifdef __cplusplus
}
#endif

#endif
