#ifndef APP_DATAPROC_SLEEPPOLICY_H
#define APP_DATAPROC_SLEEPPOLICY_H

#include <cstdint>
#include "LowPower.h"

namespace dp {
struct SleepConfig {
    uint32_t idle_ms = 30000U;
    uint32_t sleep_interval_ms = 40000U;
    uint32_t battery_check_wakes = 10U;
    uint32_t awake_window_ms = 3000U;
    uint32_t retry_backoff_ms = 1000U;
    uint32_t led_window_ms = 1700U;
};

struct SleepInputs {
    uint32_t now_ms = 0U;
    bool power_good = false;
    bool button_active = false;
    bool usb_configured = false;
    bool usb_activity = false;
    bool watchdog_pulse_active = false;
    bool debug_active = false;
    bool led_visible = false;
};

struct SleepDiagnostics {
    uint32_t sleeps = 0U;
    uint32_t timer_wakes = 0U;
    uint32_t button_wakes = 0U;
    uint32_t pg_wakes = 0U;
    uint32_t failed = 0U;
    uint32_t last_wake_bits = 0U;
    uint32_t last_sleep_ms = 0U;
    uint64_t total_slept_ms = 0U;
    uint32_t sram_check_at_boot = 0U;
    uint32_t sram_check_errors = 0U;
    uint32_t last_fail_cause = 0U;
    bool xtal32_active = false;
};

/**
 * Portable battery-only Stop sleep policy.
 *
 * Image confirmation safety: SystemNode::confirmAfterHost() only confirms when USB is configured,
 * and usb_configured is a hard sleep blocker, so Stop sleep cannot prevent or race confirmation.
 */
class SleepPolicy final {
  public:
    constexpr explicit SleepPolicy(const SleepConfig& config = {}) : config_(config) {}

    void reset(uint32_t now_ms);
    uint32_t evaluate(const SleepInputs& in);
    void onWake(uint32_t wake_bits, uint32_t now_ms, uint32_t slept_ms = 0U);

    /** True after a timer wake outside the scheduled battery-check window. */
    bool fastResleepPending() const {
        return timer_wake_pending_ && consecutive_timer_wakes_ != 0U;
    }

    const SleepDiagnostics& diagnostics() const {
        return stats_;
    }

    SleepDiagnostics diagnostics(uint32_t last_sleep_ms) const {
        SleepDiagnostics copy = stats_;
        copy.last_sleep_ms = last_sleep_ms;
        return copy;
    }

  private:
    SleepConfig config_{};
    SleepDiagnostics stats_{};
    uint32_t awake_since_ms_ = 0U;
    uint32_t required_awake_ms_ = 0U;
    uint32_t consecutive_timer_wakes_ = 0U;
    bool timer_wake_pending_ = false;
};
} // namespace dp

#endif
