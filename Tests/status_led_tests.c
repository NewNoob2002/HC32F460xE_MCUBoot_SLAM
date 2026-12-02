#include <assert.h>

#include "bsp_status_led.h"

int main(void) {
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_OFF, 0U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_BOOT, 0U) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_RECOVERY, 249U) == BSP_STATUS_LED_RED);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_RECOVERY, 250U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_RECOVERY, 1000U) == BSP_STATUS_LED_RED);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_UPDATE, 99U) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_UPDATE, 100U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_UPDATE, 200U) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_PRIMARY, 99U) == (BSP_STATUS_LED_RED | BSP_STATUS_LED_BLUE));
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_PRIMARY, 100U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_IDLE, 0U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_IDLE, 500U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_IDLE, UINT32_MAX) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_ERROR, 500U) == BSP_STATUS_LED_RED);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CHARGING_FAST, 0U) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CHARGING_FAST, 499U) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CHARGING_FAST, 500U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CHARGING_FAST, 999U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CHARGING_FAST, 1000U) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CHARGING_SLOW, 0U) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CHARGING_SLOW, 999U) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CHARGING_SLOW, 1000U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CHARGING_SLOW, 1999U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CHARGING_SLOW, 2000U) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_WAKE, 0U) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_WAKE, UINT32_MAX) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_FULL, 777U) == BSP_STATUS_LED_BLUE);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_LOW, 99U) == BSP_STATUS_LED_RED);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_LOW, 100U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CRITICAL, 100U) == 0U);
    assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_CRITICAL, 250U) == BSP_STATUS_LED_RED);
    const uint8_t double_blink[] = {BSP_STATUS_LED_RED, 0U, BSP_STATUS_LED_RED, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
    for (uint32_t i = 0U; i < 10U; ++i)
        assert(bsp_status_led_sample(BSP_STATUS_LED_MODE_APP_NO_PACK, 1000U + i * 100U + 50U) == double_blink[i]);

    const enum bsp_status_led_mode level_modes[4] = {
        BSP_STATUS_LED_MODE_APP_LEVEL_1,
        BSP_STATUS_LED_MODE_APP_LEVEL_2,
        BSP_STATUS_LED_MODE_APP_LEVEL_3,
        BSP_STATUS_LED_MODE_APP_LEVEL_4,
    };
    for (uint32_t level = 0U; level < 4U; ++level) {
        const enum bsp_status_led_mode mode = level_modes[level];
        const uint32_t blinks = level + 1U;
        for (uint32_t b = 0U; b < 4U; ++b) {
            const uint32_t start = b * 400U;
            const uint8_t expected = b < blinks ? BSP_STATUS_LED_BLUE : 0U;
            assert(bsp_status_led_sample(mode, start) == expected);
            assert(bsp_status_led_sample(mode, start + 149U) == expected);
            assert(bsp_status_led_sample(mode, start + 150U) == 0U);
            assert(bsp_status_led_sample(mode, start + 399U) == 0U);
        }
        assert(bsp_status_led_sample(mode, 1600U) == 0U);
        assert(bsp_status_led_sample(mode, 2999U) == 0U);
        assert(bsp_status_led_sample(mode, 3000U) == BSP_STATUS_LED_BLUE);
        assert(bsp_status_led_sample(mode, 3150U) == 0U);
    }

    assert(bsp_status_led_init());
    /* Mode entry anchors the burst to the first poll timestamp. */
    bsp_status_led_set_mode(BSP_STATUS_LED_MODE_APP_LEVEL_2);
    assert(bsp_status_led_channels() == BSP_STATUS_LED_BLUE);
    bsp_status_led_poll(5000U);
    assert(bsp_status_led_channels() == BSP_STATUS_LED_BLUE);
    bsp_status_led_poll(5149U);
    assert(bsp_status_led_channels() == BSP_STATUS_LED_BLUE);
    bsp_status_led_poll(5150U);
    assert(bsp_status_led_channels() == 0U);
    bsp_status_led_poll(5400U);
    assert(bsp_status_led_channels() == BSP_STATUS_LED_BLUE);
    bsp_status_led_poll(5550U);
    assert(bsp_status_led_channels() == 0U);

    /* Stop wake restart re-anchors the current mode without a mode change. */
    bsp_status_led_blank(true, 40000U);
    assert(bsp_status_led_channels() == 0U);
    bsp_status_led_restart(45000U);
    bsp_status_led_blank(false, 45000U);
    assert(bsp_status_led_channels() == BSP_STATUS_LED_BLUE);
    bsp_status_led_poll(45149U);
    assert(bsp_status_led_channels() == BSP_STATUS_LED_BLUE);
    bsp_status_led_poll(45150U);
    assert(bsp_status_led_channels() == 0U);
    bsp_status_led_poll(45400U);
    assert(bsp_status_led_channels() == BSP_STATUS_LED_BLUE);
    return 0;
}
