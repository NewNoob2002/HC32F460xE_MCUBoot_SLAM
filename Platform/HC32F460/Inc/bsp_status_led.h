#ifndef BSP_STATUS_LED_H
#define BSP_STATUS_LED_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

enum bsp_status_led_channel {
    BSP_STATUS_LED_RED = 1U << 0,
    BSP_STATUS_LED_BLUE = 1U << 2,
};

enum bsp_status_led_mode {
    BSP_STATUS_LED_MODE_OFF = 0,
    BSP_STATUS_LED_MODE_BOOT,
    BSP_STATUS_LED_MODE_RECOVERY,
    BSP_STATUS_LED_MODE_UPDATE,
    BSP_STATUS_LED_MODE_APP_PRIMARY,
    /** Battery state not known yet (before the first pack read). */
    BSP_STATUS_LED_MODE_APP_IDLE,
    BSP_STATUS_LED_MODE_APP_CHARGING_FAST,
    BSP_STATUS_LED_MODE_APP_CHARGING_SLOW,
    BSP_STATUS_LED_MODE_APP_FULL,
    BSP_STATUS_LED_MODE_APP_LOW,
    BSP_STATUS_LED_MODE_APP_CRITICAL,
    BSP_STATUS_LED_MODE_APP_NO_PACK,
    BSP_STATUS_LED_MODE_APP_LEVEL_1,
    BSP_STATUS_LED_MODE_APP_LEVEL_2,
    BSP_STATUS_LED_MODE_APP_LEVEL_3,
    BSP_STATUS_LED_MODE_APP_LEVEL_4,
    BSP_STATUS_LED_MODE_APP_WAKE,
    /** Must stay last: set_mode() clamps unknown values to it. */
    BSP_STATUS_LED_MODE_ERROR,
};

bool bsp_status_led_init(void);
void bsp_status_led_set_mode(enum bsp_status_led_mode mode);
void bsp_status_led_poll(uint32_t now_ms);
/** Restart the current mode's pattern phase at now_ms. */
void bsp_status_led_restart(uint32_t now_ms);
/** Return the currently applied LED channel bitmask. */
uint8_t bsp_status_led_channels(void);
/** Holds the LEDs at `channels` (for power measurement) until cleared; ERROR mode still shows so panics stay visible. */
void bsp_status_led_set_override(bool enabled, uint8_t channels);
/** Blank both LEDs temporarily and restore the current mode or override at now_ms when released. */
void bsp_status_led_blank(bool blank, uint32_t now_ms);
uint8_t bsp_status_led_sample(enum bsp_status_led_mode mode, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif
