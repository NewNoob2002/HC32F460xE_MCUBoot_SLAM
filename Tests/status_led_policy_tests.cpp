#include <cassert>

#include "StatusLedPolicy.h"

int main() {
    struct Case {
        dp::BatteryLedMode battery;
        bsp_status_led_mode expected;
    };
    constexpr Case cases[] = {
        {dp::BatteryLedMode::Idle, BSP_STATUS_LED_MODE_APP_IDLE},
        {dp::BatteryLedMode::FastCharging, BSP_STATUS_LED_MODE_APP_CHARGING_FAST},
        {dp::BatteryLedMode::SlowCharging, BSP_STATUS_LED_MODE_APP_CHARGING_SLOW},
        {dp::BatteryLedMode::Full, BSP_STATUS_LED_MODE_APP_FULL},
        {dp::BatteryLedMode::Low, BSP_STATUS_LED_MODE_APP_LOW},
        {dp::BatteryLedMode::Critical, BSP_STATUS_LED_MODE_APP_CRITICAL},
        {dp::BatteryLedMode::NoPack, BSP_STATUS_LED_MODE_APP_NO_PACK},
        {dp::BatteryLedMode::Level1, BSP_STATUS_LED_MODE_APP_LEVEL_1},
        {dp::BatteryLedMode::Level2, BSP_STATUS_LED_MODE_APP_LEVEL_2},
        {dp::BatteryLedMode::Level3, BSP_STATUS_LED_MODE_APP_LEVEL_3},
        {dp::BatteryLedMode::Level4, BSP_STATUS_LED_MODE_APP_LEVEL_4},
    };
    constexpr uint8_t channels[] = {0U, 0U, BSP_STATUS_LED_RED, BSP_STATUS_LED_BLUE,
                                    BSP_STATUS_LED_RED | BSP_STATUS_LED_BLUE};
    for (const auto& test : cases) {
        for (int32_t setting = -1; setting <= 5; ++setting) {
            for (const auto activity :
                 {USB_FW_UPDATE_ACTIVITY_IDLE, USB_FW_UPDATE_ACTIVITY_ACTIVE, USB_FW_UPDATE_ACTIVITY_ERROR}) {
                const auto policy = app::statusLedPolicy(test.battery, activity, setting, false);
                const auto expected = activity == USB_FW_UPDATE_ACTIVITY_ACTIVE  ? BSP_STATUS_LED_MODE_UPDATE
                                      : activity == USB_FW_UPDATE_ACTIVITY_ERROR ? BSP_STATUS_LED_MODE_ERROR
                                                                                 : test.expected;
                assert(policy.mode == expected);
                const bool override = setting >= 1 && setting <= 4 && activity != USB_FW_UPDATE_ACTIVITY_ERROR;
                assert(policy.override_enabled == override);
                assert(policy.override_channels == (override ? channels[setting] : 0U));

                const auto wake_policy = app::statusLedPolicy(test.battery, activity, setting, true);
                assert(wake_policy.mode
                       == (activity == USB_FW_UPDATE_ACTIVITY_IDLE ? BSP_STATUS_LED_MODE_APP_WAKE : expected));
                assert(wake_policy.override_enabled == override);
                assert(wake_policy.override_channels == (override ? channels[setting] : 0U));
            }
        }
    }
}
