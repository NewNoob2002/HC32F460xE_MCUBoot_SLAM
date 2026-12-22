#include <cassert>
#include <cstdint>
#include "SleepPolicy.h"

namespace {
dp::SleepInputs makeIdleInputs(uint32_t now_ms, bool led_visible = false) {
    dp::SleepInputs in{};
    in.now_ms = now_ms;
    in.led_visible = led_visible;
    return in;
}
} // namespace

int main() {
    constexpr dp::SleepConfig cfg{
        1000U, // idle_ms
        5000U, // sleep_interval_ms
        10U,   // battery_check_wakes
        3000U, // awake_window_ms
        400U,  // retry_backoff_ms
        1000U, // led_window_ms
    };
    dp::SleepPolicy policy(cfg);
    policy.reset(100U);

    // Idle threshold.
    assert(policy.evaluate(makeIdleInputs(100U)) == 0U);
    assert(policy.evaluate(makeIdleInputs(1099U)) == 0U);
    assert(policy.evaluate(makeIdleInputs(1100U)) == 5000U);

    // Every blocker restarts the idle window.
    for (int b = 0; b < 6; ++b) {
        dp::SleepInputs blocked = makeIdleInputs(2000U);
        switch (b) {
            case 0:
                blocked.power_good = true;
                break;
            case 1:
                blocked.button_active = true;
                break;
            case 2:
                blocked.usb_configured = true;
                break;
            case 3:
                blocked.usb_activity = true;
                break;
            case 4:
                blocked.watchdog_pulse_active = true;
                break;
            default:
                blocked.debug_active = true;
                break;
        }
        assert(policy.evaluate(blocked) == 0U);
        assert(policy.evaluate(makeIdleInputs(2999U)) == 0U);
        assert(policy.evaluate(makeIdleInputs(3000U)) == 5000U);
    }

    // Periodic watchdog DONE pulses defer sleep but never restart the idle window.
    policy.reset(4000U);
    for (uint32_t t = 4300U; t < 5000U; t += 300U) {
        dp::SleepInputs pulse = makeIdleInputs(t);
        pulse.watchdog_pulse_active = true;
        assert(policy.evaluate(pulse) == 0U);
    }
    dp::SleepInputs late_pulse = makeIdleInputs(5000U);
    late_pulse.watchdog_pulse_active = true;
    assert(policy.evaluate(late_pulse) == 0U);
    assert(policy.evaluate(makeIdleInputs(5001U)) == 5000U);

    // Wrap-around across UINT32_MAX.
    policy.reset(0xFFFFFF00U);
    assert(policy.evaluate(makeIdleInputs(0xFFFFFFFFU)) == 0U);
    assert(policy.evaluate(makeIdleInputs(0x000002E7U)) == 0U); // +999 ms
    assert(policy.evaluate(makeIdleInputs(0x000002E8U)) == 5000U);

    // With the LED idle, a timer wake can re-sleep as soon as the watchdog pulse finishes.
    policy.onWake(hal::WakeTimer, 10000U, 4990U);
    dp::SleepInputs pulse_in = makeIdleInputs(10000U);
    pulse_in.watchdog_pulse_active = true;
    assert(policy.evaluate(pulse_in) == 0U);
    assert(policy.evaluate(makeIdleInputs(10000U)) == 5000U);

    uint32_t wake_ms = 15000U;
    for (uint32_t wake = 2U; wake < cfg.battery_check_wakes; ++wake) {
        policy.onWake(hal::WakeTimer, wake_ms, 5000U);
        assert(policy.fastResleepPending());
        assert(policy.evaluate(makeIdleInputs(wake_ms, true)) == 0U);
        assert(policy.evaluate(makeIdleInputs(wake_ms + 999U, true)) == 0U);
        assert(policy.evaluate(makeIdleInputs(wake_ms + 1000U, true)) == 5000U);
        wake_ms += 6000U;
    }

    // The tenth wake uses the longer battery window even with the LED visible.
    policy.onWake(hal::WakeTimer, wake_ms, 5000U);
    assert(!policy.fastResleepPending());
    assert(policy.evaluate(makeIdleInputs(wake_ms + 1000U, true)) == 0U);
    assert(policy.evaluate(makeIdleInputs(wake_ms + 2999U, true)) == 0U);
    assert(policy.evaluate(makeIdleInputs(wake_ms + 3000U, true)) == 5000U);

    // Button wake and PG wake restore full idle_ms awake window and reset timer-wake streak.
    policy.onWake(hal::WakeTimer, 71000U, 5000U);
    policy.onWake(hal::WakeButton, 72000U, 1000U);
    assert(policy.evaluate(makeIdleInputs(72999U)) == 0U);
    assert(policy.evaluate(makeIdleInputs(73000U)) == 5000U);

    policy.onWake(hal::WakePowerGood, 75000U, 2000U);
    assert(policy.evaluate(makeIdleInputs(75999U)) == 0U);
    assert(policy.evaluate(makeIdleInputs(76000U)) == 5000U);

    // Failed wake enforces retry_backoff_ms and does not increment sleeps.
    policy.onWake(hal::WakeFailed, 80000U, 0U);
    assert(policy.evaluate(makeIdleInputs(80399U)) == 0U);
    assert(policy.evaluate(makeIdleInputs(80400U)) == 5000U);

    const auto& stats = policy.diagnostics();
    assert(stats.sleeps == 13U);
    assert(stats.timer_wakes == 11U);
    assert(stats.button_wakes == 1U);
    assert(stats.pg_wakes == 1U);
    assert(stats.failed == 1U);
    assert(stats.total_slept_ms == 4990U + 10U * 5000U + 1000U + 2000U);
    assert(stats.last_wake_bits == hal::WakeFailed);
    assert(stats.last_sleep_ms == 0U);

    auto longer_led_cfg = cfg;
    longer_led_cfg.battery_check_wakes = 1U;
    longer_led_cfg.led_window_ms = 3500U;
    dp::SleepPolicy longer_led_policy(longer_led_cfg);
    longer_led_policy.onWake(hal::WakeTimer, 10000U);
    assert(longer_led_policy.evaluate(makeIdleInputs(13499U, true)) == 0U);
    assert(longer_led_policy.evaluate(makeIdleInputs(13500U, true)) == 5000U);

    // Default led_window_ms (1700 ms) keeps timer wakes awake until the 4-blink level burst completes.
    constexpr dp::SleepConfig default_cfg{};
    assert(default_cfg.led_window_ms == 1700U);
    dp::SleepPolicy default_policy(default_cfg);
    default_policy.reset(0U);
    default_policy.onWake(hal::WakeTimer, 50000U, 40000U);
    assert(default_policy.fastResleepPending());
    assert(default_policy.evaluate(makeIdleInputs(51699U, true)) == 0U);
    assert(default_policy.evaluate(makeIdleInputs(51700U, true)) == default_cfg.sleep_interval_ms);

    return 0;
}
