#include <cassert>
#include <cstdint>
#include "SleepPolicy.h"

namespace {
dp::SleepInputs makeIdleInputs(uint32_t now_ms) {
    dp::SleepInputs in{};
    in.now_ms = now_ms;
    return in;
}
} // namespace

int main() {
    constexpr dp::SleepConfig cfg{
        1000U, // idle_ms
        5000U, // sleep_interval_ms
        3U,    // battery_check_wakes
        200U,  // awake_window_ms
        400U,  // retry_backoff_ms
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

    // Timer-only wake re-sleeps immediately once watchdog pulse finishes, until N-th wake.
    policy.onWake(hal::WakeTimer, 10000U, 4990U);
    dp::SleepInputs pulse_in = makeIdleInputs(10000U);
    pulse_in.watchdog_pulse_active = true;
    assert(policy.evaluate(pulse_in) == 0U);
    assert(policy.evaluate(makeIdleInputs(10001U)) == 5000U);

    // Second consecutive timer wake also re-sleeps immediately.
    policy.onWake(hal::WakeTimer, 15000U, 5000U);
    assert(policy.evaluate(makeIdleInputs(15000U)) == 5000U);

    // Third (N-th) consecutive timer wake stays awake for awake_window_ms.
    policy.onWake(hal::WakeTimer, 20000U, 5000U);
    assert(policy.evaluate(makeIdleInputs(20000U)) == 0U);
    assert(policy.evaluate(makeIdleInputs(20199U)) == 0U);
    assert(policy.evaluate(makeIdleInputs(20200U)) == 5000U);

    // Button wake and PG wake restore full idle_ms awake window and reset timer-wake streak.
    policy.onWake(hal::WakeTimer, 25000U, 5000U);
    policy.onWake(hal::WakeButton, 26000U, 1000U);
    assert(policy.evaluate(makeIdleInputs(26999U)) == 0U);
    assert(policy.evaluate(makeIdleInputs(27000U)) == 5000U);

    policy.onWake(hal::WakePowerGood, 30000U, 2000U);
    assert(policy.evaluate(makeIdleInputs(30999U)) == 0U);
    assert(policy.evaluate(makeIdleInputs(31000U)) == 5000U);

    // Failed wake enforces retry_backoff_ms and does not increment sleeps.
    policy.onWake(hal::WakeFailed, 35000U, 0U);
    assert(policy.evaluate(makeIdleInputs(35399U)) == 0U);
    assert(policy.evaluate(makeIdleInputs(35400U)) == 5000U);

    const auto& stats = policy.diagnostics();
    assert(stats.sleeps == 6U);
    assert(stats.timer_wakes == 4U);
    assert(stats.button_wakes == 1U);
    assert(stats.pg_wakes == 1U);
    assert(stats.failed == 1U);
    assert(stats.total_slept_ms == 4990U + 5000U + 5000U + 5000U + 1000U + 2000U);
    assert(stats.last_wake_bits == hal::WakeFailed);
    assert(stats.last_sleep_ms == 0U);

    return 0;
}
