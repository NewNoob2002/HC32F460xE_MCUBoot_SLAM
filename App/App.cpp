#include "App.h"
#include "StatusLedPolicy.h"
#include "bsp_clock.h"
#include "bsp_isr.h"
#include "bsp_log_uart.h"
#include "bsp_panic.h"
#include "bsp_recovery_request.h"
#include "bsp_reset.h"
#include "bsp_stack.h"
#include "bsp_status_led.h"
#include "bsp_timebase.h"
#include "bsp_write_protection.h"
#include "core_debug.h"

#if defined(BSP_DEBUG) && APP_SLEEP_ENABLE
#include <cinttypes>
#include <cstdio>
#endif

namespace {
constexpr uint32_t AppSystemClockHz = 50000000U;
#if APP_SLEEP_ENABLE
static_assert(APP_SLEEP_INTERVAL_MS > 0U && APP_SLEEP_INTERVAL_MS <= hal::Hc32LowPower::MaxSleepMs,
              "APP_SLEEP_INTERVAL_MS must be in 1..Hc32LowPower::MaxSleepMs");
#endif
} // namespace

#if defined(BSP_DEBUG)
namespace {
debug::Service* g_log_sink = nullptr;
}

/* Copies each EasyLogger line into the Debug Link log ring, like the UART/RTT console. */
extern "C" void core_debug_forward(const char* line, size_t size) {
    // EasyLogger may be called from an interrupt handler, but the Debug Service ring is main-loop only.
    if (g_log_sink != nullptr && !bsp_in_isr())
        g_log_sink->log_line(line, size, bsp_millis());
}
#endif

#if APP_PHASE2_HIL_MODE != 0
#include "phase2_hil.h"
volatile int g_app_confirm_result;

[[noreturn]] void App::runPhase2Hil() {
    bsp_status_led_set_mode(BSP_STATUS_LED_MODE_APP_PRIMARY);
    g_app_confirm_result = phase2_hil_run(APP_PHASE2_HIL_MODE);
    if (g_app_confirm_result != 0)
        bsp_panic("app startup check failed");
    bsp_write_protection_restore();
    for (;;) {
        bsp_delay_ms(1U);
        bsp_status_led_poll(bsp_millis());
    }
}
#else
extern "C" {
app::DiagnosticsSnapshot g_app_diagnostics{};
}

app::StackUsage App::readStackUsage() {
    const bsp_stack_usage_t usage = bsp_stack_usage();
    return {usage.size_bytes, usage.peak_bytes};
}

[[noreturn]] void App::runApplication() {
    const uint32_t sram_check_at_boot = low_power_.captureSramCheckAtBoot();
    bsp_status_led_set_mode(BSP_STATUS_LED_MODE_APP_IDLE);
    // Settings fall back to defaults without storage; keep running but report it once the log sink exists.
    const bool settings_storage_ready = settings_store_.init();
#if APP_DISCHARGE_LOG
    discharge_log_.init(bsp_millis());
#endif
    if (!settings_.init(broker_))
        bsp_panic("app settings init failed");
    (void)power_.init(broker_, bsp_millis());
    (void)charger_.init(broker_, bsp_millis());
#if APP_SLEEP_ENABLE
    sleep_ready_ = low_power_.init();
#endif
    if (!system_.init(broker_, bsp_millis()))
        bsp_panic("app watchdog init failed");
    if (update_.init(broker_) != 0)
        bsp_panic("app USB init failed");
    if (!diagnostics_.init(broker_, bsp_millis()))
        bsp_panic("app diagnostics init failed");
    dp::SleepDiagnostics startup_sleep{};
    startup_sleep.sram_check_at_boot = sram_check_at_boot;
    diagnostics_.setSleep(startup_sleep);

    if (!debug_.init(broker_, usb_fw_update_serial(), bsp_reset_capture()))
        bsp_panic("app debug init failed");
    if (!settings_storage_ready)
        debug_.log(2U, bsp_millis(), "settings storage unavailable; using defaults");
#if APP_SLEEP_ENABLE
    if (!sleep_ready_)
        debug_.log(2U, bsp_millis(), "low-power init failed; sleep disabled");
    else
        sleep_policy_.reset(bsp_millis());
#endif
    debug_.log(3U, bsp_millis(), "app startup complete");
    bsp_write_protection_restore();
    bool wake_indication = false;
#if APP_SLEEP_ENABLE
    constexpr uint32_t WakeIndicationMs = 200U;
    uint32_t wake_indication_started_ms = 0U;
    bool sleep_clock_ready = false;
#if defined(BSP_DEBUG)
    constexpr uint32_t StopFailureLogPeriodMs = 10000U;
    bool stop_failure_logged = false;
    uint32_t last_stop_failure_log_ms = 0U;
    uint32_t suppressed_stop_failures = 0U;
#endif
#endif
    for (;;) {
        const uint32_t now_ms = bsp_millis();
        system_.poll(now_ms);
        const auto action = update_.poll(now_ms);
        int32_t override_setting = 0;
        (void)settings_.get(dp::LedOverrideKey, override_setting);
#if APP_SLEEP_ENABLE
        wake_indication = wake_indication && now_ms - wake_indication_started_ms < WakeIndicationMs;
#endif
        const auto led = app::statusLedPolicy(dp::batteryLedMode(power_.state(), charger_.state()),
                                              update_.state().usb.activity, override_setting, wake_indication);
        bsp_status_led_set_override(led.override_enabled, led.override_channels);
        bsp_status_led_set_mode(led.mode);
        // A failed confirm write leaves the image unconfirmed; the panic stops feeding the external watchdog, whose
        // reset lets MCUboot revert to the previous image.
        if (system_.confirmAfterHost(update_.state().usb.configured != 0U, APP_AUTO_CONFIRM != 0) != 0)
            bsp_panic("app image confirm failed");
#if APP_DISCHARGE_LOG
        const uint32_t power_refresh = power_.refreshCount();
#endif
        (void)broker_.handleTimers(now_ms);
#if APP_DISCHARGE_LOG
        const auto& log_charger = charger_.state();
        using Supply = dp::DischargeLog::Supply;
        const auto supply = !log_charger.valid       ? Supply::Unknown
                            : log_charger.power_good ? Supply::External
                                                     : Supply::Battery;
        const bool refreshed = power_refresh != power_.refreshCount();
        bool sample_pack = refreshed;
#if APP_SLEEP_ENABLE
        // Short-wake refreshes still count for PG debounce. Log battery samples in scheduled refresh windows.
        sample_pack = sample_pack && (!sleep_policy_.fastResleepPending() || supply == Supply::External);
#endif
        const auto& log_power = power_.state();
        const auto* pack = sample_pack && log_power.battery_status_result[dp::ChargedPackSlot] == hal::Ok
                               ? &log_power.battery_telemetry[dp::ChargedPackSlot]
                               : nullptr;
        if (!discharge_log_.poll(bsp_millis(), supply, refreshed, pack))
            debug_.log(2U, bsp_millis(), "discharge log storage write failed");
#endif
        const bool debug_reset = debug_.poll(now_ms);
        if (action == USB_FW_UPDATE_ACTION_RESET_TO_RECOVERY)
            bsp_recovery_request_set();
        if (action != USB_FW_UPDATE_ACTION_NONE || debug_reset)
            bsp_system_reset();
        bsp_status_led_poll(bsp_millis());
#if APP_SLEEP_ENABLE
        if (sleep_ready_ && !sleep_clock_ready && low_power_.pollClock()) {
            sleep_clock_ready = true;
            startup_sleep.xtal32_active = low_power_.xtal32Active();
            diagnostics_.setSleep(startup_sleep);
        }
        if (sleep_clock_ready) {
            const auto& charger_state = charger_.state();
            const auto& usb_state = update_.state().usb;
            const dp::SleepInputs inputs{
                bsp_millis(),
                !charger_state.valid || charger_state.power_good,
                low_power_.buttonActive(),
                // VBUS sensing is disabled, so `configured` stays set after unplug until the next bus reset. USB
                // VBUS is the charger input, so a valid low PG means no link (HIL 2026-11-20: board never re-slept).
                usb_state.configured != 0U && charger_state.power_good,
                usb_state.activity != USB_FW_UPDATE_ACTIVITY_IDLE,
                watchdog_.isPulseActive(),
                false,
                led.mode != BSP_STATUS_LED_MODE_APP_IDLE,
            };
            const uint32_t sleep_ms = sleep_policy_.evaluate(inputs);
            if (sleep_ms > 0U && !wake_indication) {
                const uint32_t wake_bits = low_power_.stop(sleep_ms);
                wake_indication_started_ms = bsp_millis();
                // Stop can report a GPIO reason when an active input aborts entry.
                wake_indication =
                    (wake_bits & hal::WakeFailed) == 0U && (wake_bits & (hal::WakeButton | hal::WakePowerGood)) != 0U;
                sleep_policy_.onWake(wake_bits, wake_indication_started_ms, low_power_.lastSleepMs());
                auto stats = sleep_policy_.diagnostics(low_power_.lastSleepMs());
                stats.sram_check_at_boot = sram_check_at_boot;
                stats.sram_check_errors = low_power_.sramCheckErrors();
                stats.last_fail_cause = low_power_.lastFailCause();
                stats.xtal32_active = low_power_.xtal32Active();
                diagnostics_.setSleep(stats);
#if defined(BSP_DEBUG)
                const bool stop_failed = (wake_bits & hal::WakeFailed) != 0U;
                uint32_t suppressed = 0U;
                if (stop_failed) {
                    if (stop_failure_logged
                        && wake_indication_started_ms - last_stop_failure_log_ms < StopFailureLogPeriodMs) {
                        ++suppressed_stop_failures;
                        continue;
                    }
                    stop_failure_logged = true;
                    last_stop_failure_log_ms = wake_indication_started_ms;
                    suppressed = suppressed_stop_failures;
                    suppressed_stop_failures = 0U;
                }

                // The battery refresh runs on a later loop iteration, so use the cached charged-pack telemetry.
                const auto& wake_power = power_.state();
                const auto& battery = wake_power.battery_telemetry[dp::ChargedPackSlot];
                char soc[6] = "-";
                if (wake_power.battery_status_result[dp::ChargedPackSlot] == hal::Ok
                    && battery.relative_soc_percent <= 100U)
                    (void)std::snprintf(soc, sizeof(soc), "%u", static_cast<unsigned>(battery.relative_soc_percent));
                hal::ChargerSample wake_charger{};
                const bool pg = signals_.read(wake_charger) ? wake_charger.power_good : charger_state.power_good;
                unsigned dlog_count = 0U;
                const char* dlog_end = "";
#if APP_DISCHARGE_LOG
                dlog_count = discharge_log_.count();
                dlog_end = discharge_log_.ended() ? "E" : "";
#endif
                // Raw output avoids a prefix. Hex counters bound the line length as counts grow.
                // The failure group is total:cause+suppressed, with the cause in decimal.
                elog_raw("wake t=%" PRIu32 " bits=0x%" PRIx32 " ms=%" PRIu32 " n=%" PRIx32 "/%" PRIx32 "/%" PRIx32
                         "/%" PRIx32 " fail=%" PRIx32 ":%" PRIu32 "+%" PRIx32 " ram=0x%" PRIx32 "/%" PRIx32
                         " pg=%u soc=%s mv=%u ma=%d dlog=%u%s led=%u clk=%c" ELOG_NEWLINE_SIGN,
                         wake_indication_started_ms / 1000U, wake_bits, stats.last_sleep_ms, stats.sleeps,
                         stats.timer_wakes, stats.button_wakes, stats.pg_wakes, stats.failed, stats.last_fail_cause,
                         suppressed, stats.sram_check_at_boot, stats.sram_check_errors, static_cast<unsigned>(pg), soc,
                         static_cast<unsigned>(battery.voltage_mv), static_cast<int>(battery.current_ma), dlog_count,
                         dlog_end, static_cast<unsigned>(led.mode), stats.xtal32_active ? 'x' : 'l');
#endif
                continue;
            }
        }
#endif
        bsp_wait_for_interrupt();
    }
}
#endif

[[noreturn]] void App::run() {
    // Before any interrupt source is enabled: the watermark must cover all later MSP use and the guard all overflows.
    bsp_stack_init();
    bsp_write_protection_unlock();
    bsp_debug_port_use_swd();
    if (!bsp_clock_init())
        bsp_panic("app clock init failed");
    // The App needs no 200 MHz work (Boot keeps 200 MHz for ECDSA). HIL 2026-11-04 at 5 V: 50 MHz saves ~4.5 mA of
    // ~34 mA input; USB enumerates and updates at 25/50 MHz but not with an 8 MHz SYSCLK, so 50 MHz keeps margin.
    if (!bsp_clock_set_pll_hz(AppSystemClockHz))
        bsp_panic("app clock reduce failed");
    if (!bsp_timebase_init())
        bsp_panic("app timebase init failed");
    (void)bsp_log_uart_init();
#if defined(BSP_DEBUG)
    // The log ring is valid before Service::init(), so startup lines are kept until a host streams them.
    g_log_sink = &debug_;
#endif
    CORE_DEBUG_INIT();
    CORE_DEBUG_PRINTF("%s", "app startup");
    if (!bsp_status_led_init())
        bsp_panic("app status LED init failed");
#if APP_PHASE2_HIL_MODE != 0
    runPhase2Hil();
#else
    runApplication();
#endif
}
