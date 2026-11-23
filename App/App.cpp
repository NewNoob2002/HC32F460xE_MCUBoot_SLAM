#include "App.h"
#include "StatusLedPolicy.h"
#include "bsp_clock.h"
#include "bsp_isr.h"
#include "bsp_log_uart.h"
#include "bsp_panic.h"
#include "bsp_recovery_request.h"
#include "bsp_reset.h"
#include "bsp_status_led.h"
#include "bsp_timebase.h"
#include "bsp_write_protection.h"
#include "core_debug.h"

namespace {
constexpr uint32_t AppSystemClockHz = 50000000U;
}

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

[[noreturn]] void App::runApplication() {
    bsp_status_led_set_mode(BSP_STATUS_LED_MODE_APP_IDLE);
    // Settings fall back to defaults without storage; keep running but report it once the log sink exists.
    const bool settings_storage_ready = settings_store_.init();
    if (!settings_.init(broker_))
        bsp_panic("app settings init failed");
    (void)power_.init(broker_, bsp_millis());
    (void)charger_.init(broker_, bsp_millis());
    if (!system_.init(broker_, bsp_millis()))
        bsp_panic("app watchdog init failed");
    if (update_.init(broker_) != 0)
        bsp_panic("app USB init failed");
    if (!diagnostics_.init(broker_, bsp_millis()))
        bsp_panic("app diagnostics init failed");

    if (!debug_.init(broker_, usb_fw_update_serial(), bsp_reset_capture()))
        bsp_panic("app debug init failed");
    if (!settings_storage_ready)
        debug_.log(2U, bsp_millis(), "settings storage unavailable; using defaults");
    debug_.log(3U, bsp_millis(), "app startup complete");
    bsp_write_protection_restore();
    bool wake_indication = false;
    for (;;) {
        const uint32_t now_ms = bsp_millis();
        system_.poll(now_ms);
        const auto action = update_.poll(now_ms);
        int32_t override_setting = 0;
        (void)settings_.get(dp::LedOverrideKey, override_setting);
        const auto led = app::statusLedPolicy(dp::batteryLedMode(power_.state(), charger_.state()),
                                              update_.state().usb.activity, override_setting, wake_indication);
        bsp_status_led_set_override(led.override_enabled, led.override_channels);
        bsp_status_led_set_mode(led.mode);
        // A failed confirm write leaves the image unconfirmed; the panic stops feeding the external watchdog, whose
        // reset lets MCUboot revert to the previous image.
        if (system_.confirmAfterHost(update_.state().usb.configured != 0U, APP_AUTO_CONFIRM != 0) != 0)
            bsp_panic("app image confirm failed");
        (void)broker_.handleTimers(now_ms);
        const bool debug_reset = debug_.poll(now_ms);
        if (action == USB_FW_UPDATE_ACTION_RESET_TO_RECOVERY)
            bsp_recovery_request_set();
        if (action != USB_FW_UPDATE_ACTION_NONE || debug_reset)
            bsp_system_reset();
        bsp_status_led_poll(bsp_millis());
        bsp_wait_for_interrupt();
    }
}
#endif

[[noreturn]] void App::run() {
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
