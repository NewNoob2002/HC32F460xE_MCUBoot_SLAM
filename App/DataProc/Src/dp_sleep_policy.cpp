#include "SleepPolicy.h"

#include <algorithm>

namespace dp {
void SleepPolicy::reset(uint32_t now_ms) {
    awake_since_ms_ = now_ms;
    required_awake_ms_ = config_.idle_ms;
    consecutive_timer_wakes_ = 0U;
    timer_wake_pending_ = false;
}

uint32_t SleepPolicy::evaluate(const SleepInputs& in) {
    if (config_.sleep_interval_ms == 0U)
        return 0U;

    const bool external_blocker =
        in.power_good || in.button_active || in.usb_configured || in.usb_activity || in.debug_active;
    if (external_blocker) {
        timer_wake_pending_ = false;
        consecutive_timer_wakes_ = 0U;
        awake_since_ms_ = in.now_ms;
        required_awake_ms_ = config_.idle_ms;
        return 0U;
    }

    // Only defer while a DONE pulse finishes. The periodic watchdog pulse is not user activity: restarting the idle
    // window here would keep a battery-only board awake forever (HIL 2026-11-20: 3000 ms pulse vs 30000 ms idle).
    if (in.watchdog_pulse_active)
        return 0U;

    const uint32_t led_window_ms = timer_wake_pending_ && in.led_visible ? config_.led_window_ms : 0U;
    if (static_cast<uint32_t>(in.now_ms - awake_since_ms_) < std::max(required_awake_ms_, led_window_ms))
        return 0U;

    timer_wake_pending_ = false;
    return config_.sleep_interval_ms;
}

void SleepPolicy::onWake(uint32_t wake_bits, uint32_t now_ms, uint32_t slept_ms) {
    stats_.last_wake_bits = wake_bits;
    stats_.last_sleep_ms = slept_ms;
    awake_since_ms_ = now_ms;
    timer_wake_pending_ = wake_bits == hal::WakeTimer;

    if ((wake_bits & hal::WakeFailed) != 0U) {
        ++stats_.failed;
        consecutive_timer_wakes_ = 0U;
        required_awake_ms_ = config_.retry_backoff_ms;
        return;
    }

    ++stats_.sleeps;
    stats_.total_slept_ms += slept_ms;
    if ((wake_bits & hal::WakeTimer) != 0U)
        ++stats_.timer_wakes;
    if ((wake_bits & hal::WakeButton) != 0U)
        ++stats_.button_wakes;
    if ((wake_bits & hal::WakePowerGood) != 0U)
        ++stats_.pg_wakes;

    if (timer_wake_pending_) {
        ++consecutive_timer_wakes_;
        required_awake_ms_ = 0U;
        if (config_.battery_check_wakes != 0U && consecutive_timer_wakes_ >= config_.battery_check_wakes) {
            consecutive_timer_wakes_ = 0U;
            required_awake_ms_ = config_.awake_window_ms;
        }
    } else {
        consecutive_timer_wakes_ = 0U;
        required_awake_ms_ = config_.idle_ms;
    }
}
} // namespace dp
