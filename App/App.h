#ifndef APP_APP_H
#define APP_APP_H
#include "DataProc.h"
#include "DebugService.h"
#include "Diagnostics.h"
#include "Hc32ChargerSignals.h"
#include "Hc32ExternalWatchdog.h"
#include "Hc32I2cBus.h"
#include "Hc32LowPower.h"
#include "Hc32PowerDevices.h"
#include "Hc32SettingsStore.h"
#include "SleepPolicy.h"

/** Assembles static resources and sequences startup and the cooperative loop; nodes own domain behavior. */
class App final {
  public:
    [[noreturn]] void run();

  private:
#if APP_PHASE2_HIL_MODE == 0
    // Members construct in declaration order and destruct in reverse; the broker outlives all nodes.
    DataBroker broker_{};
    hal::Hc32I2cBus battery_bus_{hal::Hc32I2cBusId::Battery};
#if defined(BSP_I2C2_V10_PINS)
    // V1.0 boards: the MP2762A shares I2C2 with the packs.
    hal::I2cBus& charger_bus_{battery_bus_};
#else
    hal::Hc32I2cBus charger_bus_{hal::Hc32I2cBusId::Charger};
#endif
    hal::Hc32PowerDevices power_devices_{battery_bus_, charger_bus_};
    hal::Hc32ExternalWatchdog watchdog_{};
    hal::Hc32LowPower low_power_{};
    hal::Hc32ChargerSignals signals_{};
    hal::Hc32SettingsStore settings_store_{};
    dp::SettingsNode settings_{settings_store_};
#if APP_DISCHARGE_LOG
    hal::Hc32SettingsStore discharge_store_{"app.discharge"};
    dp::DischargeLog discharge_log_{discharge_store_};
    debug::Service debug_{settings_, battery_bus_, charger_bus_, &discharge_log_};
#else
    debug::Service debug_{settings_, battery_bus_, charger_bus_};
#endif
    dp::PowerNode power_{power_devices_};
    dp::ChargerNode charger_{signals_};
    dp::SystemNode system_{watchdog_};
    dp::UpdateNode update_{};
    app::Diagnostics diagnostics_{g_app_diagnostics, readStackUsage};
#if APP_SLEEP_ENABLE
    dp::SleepPolicy sleep_policy_{dp::SleepConfig{
        APP_SLEEP_IDLE_MS,
        APP_SLEEP_INTERVAL_MS,
        APP_SLEEP_BATTERY_CHECK_WAKES,
        APP_SLEEP_AWAKE_WINDOW_MS,
        1000U,
        APP_SLEEP_LED_WINDOW_MS,
    }};
    bool sleep_ready_{false};
#if defined(BSP_DEBUG)
    bool stop_failure_logged_{false};
    uint32_t last_stop_failure_log_ms_{0U};
    uint32_t suppressed_stop_failures_{0U};
#endif
#endif
    static app::StackUsage readStackUsage();
    uint32_t initApplication();
#if APP_DISCHARGE_LOG
    void pollDischargeLog(bool refreshed);
#endif
#if APP_SLEEP_ENABLE && defined(BSP_DEBUG)
    void logStopWake(uint32_t wake_ms, uint32_t wake_bits, const dp::SleepDiagnostics& stats, bool fallback_pg,
                     uint8_t led_mode);
#endif
    [[noreturn]] void runApplication();
#else
    [[noreturn]] void runPhase2Hil();
#endif
};

#endif
