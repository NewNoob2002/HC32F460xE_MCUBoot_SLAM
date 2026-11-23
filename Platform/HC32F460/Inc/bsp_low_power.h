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
    BSP_WAKE_TIMER = 1U << 0,      /* Wakeup timer (WKTM) expired. */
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

/* Upper bound for one Stop interval. It stays well below the TPL5010 deadline so the caller can feed the external
 * watchdog after every timer wake. */
#define BSP_LOW_POWER_MAX_SLEEP_MS 30000UL

/** Captures CKSR and clears latched SRAM check and SRAM NMI flags at application startup. */
uint32_t bsp_low_power_capture_sram_check(void);

/* Configures PA8 as pulled-up input with EIRQ8 falling-edge wake, PA5 EIRQ5 rising-edge wake and the WKTM wakeup
 * timer. Call after bsp_charger_signals_init() with write protection unlocked; PA5 stays a plain readable input. */
bool bsp_low_power_init(void);

/* True while PA8 reads low (switch closed). False before initialisation. */
bool bsp_low_power_button_active(void);

/* Turns off switchable loads (status LEDs), enters Stop for at most sleep_ms (1..BSP_LOW_POWER_MAX_SLEEP_MS) and
 * returns the wake reason mask. Before returning it restores the pre-sleep system clock and advances bsp_millis() by
 * the measured sleep time. It never resets the MCU and does not feed the external watchdog; the caller feeds it
 * immediately after return. */
uint32_t bsp_low_power_stop(uint32_t sleep_ms);

/* Milliseconds actually spent in the last bsp_low_power_stop(), derived from the wakeup timer. */
uint32_t bsp_low_power_last_sleep_ms(void);

/** Returns the number of valid Stop attempts that observed disabled SRAM check flags. */
uint32_t bsp_low_power_sram_check_errors(void);

/** Returns the first failing pre-entry check from the most recent Stop attempt. */
bsp_stop_fail_cause_t bsp_low_power_last_fail_cause(void);

#ifdef __cplusplus
}
#endif

#endif
