#include "DataProc.h"
#include "FakeI2cBus.h"
#include "Hc32PowerDevices.h"
#include "TestDataNode.h"

/** In-memory settings store; nothing is preloaded, so the table defaults apply. */
class Store final : public hal::SettingsStore {
  public:
    bool load(uint8_t*, std::size_t, std::size_t& length) override {
        length = 0U;
        return false;
    }
    bool save(const uint8_t*, std::size_t) override {
        return true;
    }
};

static void check(hal::Status alternate_result, hal::Status init_result) {
    DataBroker broker;
    FakeI2cBus bus;
    bus.probe_results[0] = hal::AddressNack;
    bus.probe_results[1] = alternate_result;
    bus.probe_results[2] = hal::BusBusy;
    bus.init_result = init_result;
    hal::Hc32PowerDevices devices(bus);
    dp::PowerNode power(devices);
    TestDataNode sub;
    assert(power.init(broker, 0U));
    assert(!power.init(broker, 0U));
    assert(bus.init_count == 1U && bus.probe_count == 4U);
    assert((bus.probes == std::array<uint8_t, 4>{0x0BU, 0x0CU, 0x08U, 0x5CU}));
    assert(sub.init(broker, "sub") == DataNode::RES_OK);
    assert(dp::Power::subscribe(sub) == DataNode::RES_OK);
    dp::PowerState state{};
    assert(dp::Power::pull(sub, state) == DataNode::RES_OK);
    assert(state.bus_init_result == init_result);
    assert(state.battery_default_probe_result == hal::AddressNack);
    assert(state.battery_alternate_probe_result == alternate_result);
    assert(state.source_probe_result == hal::BusBusy);
    assert(state.charger_probe_result == hal::Ok);
    // A working bus writes the fixed input limit (setting default 1500 mA) at init: REG0FH and REG00H, each read plus
    // read-back; the HUSB238 is not consulted.
    const unsigned charger_reads = init_result == hal::Ok ? 4U : 0U;
    if (init_result == hal::Ok)
        assert(state.input_limit_ma == 1500U && bus.mp_regs[0x00] == 30U && bus.mp_regs[0x0F] == 30U
               && bus.mp_writes == 2U);
    if (alternate_result == hal::Ok) {
        assert(bus.reads == 4U + charger_reads && state.battery_alternate_identity.device_type == 0x4500U);
        assert(state.battery_alternate_identity_result == hal::Ok);
    } else {
        assert(bus.reads == charger_reads && bus.writes == 0U);
        assert(state.battery_alternate_identity_result == alternate_result);
    }
    assert(sub.notify(dp::names::Power, &state, sizeof(state)) == DataNode::RES_UNSUPPORTED_REQUEST);
    // Battery polling starts only on a working bus; until the first tick both slots stay invalid.
    assert(power.hasTimer() == (init_result == hal::Ok));
    assert(state.battery_status_result[0] == hal::NotReady);
    assert(state.battery_status_result[1] == hal::NotReady);
}

/* Each timer tick reads both pack addresses and keeps a per-slot result. */
static void batteryRefresh() {
    DataBroker broker;
    FakeI2cBus bus;
    bus.probe_results[1] = hal::AddressNack; // skip the identity read
    hal::Hc32PowerDevices devices(bus);
    dp::PowerNode power(devices);
    TestDataNode sub;
    assert(power.init(broker, 0U));
    assert(sub.init(broker, "sub") == DataNode::RES_OK && dp::Power::subscribe(sub) == DataNode::RES_OK);
    bus.reads = 0U; // ignore the init-time input limit write
    bus.sbs = true;
    bus.read_result = hal::AddressNack;
    bus.sbs_absent_address = hal::BQ40Z50::DefaultAddress;
    bus.sbs_words[0x09] = 7900U;
    bus.sbs_words[0x0D] = 55U;
    bus.mp_regs[0x13] = 0x08U;
    bus.mp_regs[0x14] = 0x40U;
    bus.mp_regs[0x16] = 0x34U; // battery voltage word 0x1234, little-endian
    bus.mp_regs[0x17] = 0x12U;
    bus.mp_regs[0x1F] = 0xABU;
    (void)broker.handleTimers(dp::BatteryPeriodMs - 1U);
    assert(bus.reads == 0U);
    (void)broker.handleTimers(dp::BatteryPeriodMs);
    assert(bus.mp_regs[0x08] == 0x10U);
    dp::PowerState state{};
    assert(dp::Power::pull(sub, state) == DataNode::RES_OK);
    assert(state.battery_status_result[0] == hal::AddressNack);
    assert(state.battery_status_result[1] == hal::Ok);
    assert(state.battery_telemetry[1].voltage_mv == 7900U && state.battery_telemetry[1].relative_soc_percent == 55U);
    assert(state.charger_status_result == hal::Ok);
    assert(state.charger_telemetry.status_flags == 0x08U && state.charger_telemetry.fault_flags == 0x40U);
    assert(state.charger_telemetry.battery_voltage_code == 0x1234U
           && state.charger_telemetry.input_current_code == 0xAB00U);

    // A failed charger read keeps the previous registers and reports the error.
    bus.mp_result = hal::AddressNack;
    bus.mp_regs[0x13] = 0U;
    (void)broker.handleTimers(2U * dp::BatteryPeriodMs);
    assert(dp::Power::pull(sub, state) == DataNode::RES_OK);
    assert(state.charger_status_result == hal::AddressNack && state.charger_telemetry.status_flags == 0x08U);
    assert(state.charger_mode == dp::ChargerMode::Active && state.charger_control_result == hal::AddressNack);
}
/* No pack: suspend the charger after a debounce, keep re-applying it, and lift it periodically for a sleeping pack. */
static void chargerSuspend() {
    DataBroker broker;
    FakeI2cBus bus;
    bus.probe_results[1] = hal::AddressNack;
    hal::Hc32PowerDevices devices(bus);
    dp::PowerNode power(devices);
    TestDataNode sub;
    assert(power.init(broker, 0U));
    assert(sub.init(broker, "sub") == DataNode::RES_OK && dp::Power::subscribe(sub) == DataNode::RES_OK);
    bus.sbs = true;
    bus.read_result = hal::AddressNack;
    bus.sbs_absent_address = hal::BQ40Z50::DefaultAddress;
    bus.sbs_fail_reg = 0x03;   // the alternate pack fails its first word: both packs absent
    bus.mp_regs[0x08] = 0x96U; // V1.1 read-back 0x16 plus a set REG_RST bit, which must never be written back
    uint32_t now = 0U;
    dp::PowerState state{};
    const auto tick = [&]() {
        now += dp::BatteryPeriodMs;
        (void)broker.handleTimers(now);
        assert(dp::Power::pull(sub, state) == DataNode::RES_OK);
    };
    for (uint8_t i = 1U; i < dp::ChargerSuspendAfterTicks; ++i) {
        tick();
        assert(state.charger_mode == dp::ChargerMode::Active);
    }
    assert(bus.mp_regs[0x08] == 0x16U); // REG_RST cleared, charging allowed during debounce
    tick();
    // Suspend sets SUSP_EN and clears CHG_EN and nothing else.
    assert(state.charger_mode == dp::ChargerMode::Suspended && state.charger_control_result == hal::Ok);
    assert(bus.mp_regs[0x08] == 0x0EU);
    tick();
    assert(state.charger_mode == dp::ChargerMode::Suspended && bus.mp_regs[0x08] == 0x0EU);
    bus.mp_regs[0x08] = 0x16U; // input replug resets the MP2762A to its defaults
    tick();
    assert(bus.mp_regs[0x08] == 0x0EU);
    while (state.charger_mode == dp::ChargerMode::Suspended)
        tick();
    // The wake window starts ChargerWakeIntervalTicks after entering suspend (3 ticks already elapsed above).
    assert(now == (dp::ChargerSuspendAfterTicks + dp::ChargerWakeIntervalTicks) * dp::BatteryPeriodMs);
    assert(state.charger_mode == dp::ChargerMode::WakeProbe && bus.mp_regs[0x08] == 0x16U);
    for (uint8_t i = 1U; i < dp::ChargerWakeWindowTicks; ++i) {
        tick();
        assert(state.charger_mode == dp::ChargerMode::WakeProbe);
    }
    tick();
    assert(state.charger_mode == dp::ChargerMode::Suspended && bus.mp_regs[0x08] == 0x0EU);
    // The output-only pack (0x0C) answering must not wake the charger.
    bus.sbs_fail_reg = -1;
    tick();
    assert(state.battery_status_result[1] == hal::Ok && state.charger_mode == dp::ChargerMode::Suspended);
    // The charged pack (0x0B) answering resumes charging at once, with its request applied.
    bus.expected_address = hal::BQ40Z50::DefaultAddress;
    bus.sbs_absent_address = hal::BQ40Z50::AlternateAddress;
    bus.sbs_words[0x15] = 8200U;
    bus.sbs_words[0x14] = 2000U;
    tick();
    assert(state.charger_mode == dp::ChargerMode::Active && state.charge_allowed);
    assert(bus.mp_regs[0x08] == 0x16U && state.charger_control_result == hal::Ok);
    // A register that does not take the value is reported, not assumed.
    bus.sbs_fail_reg = 0x03;
    bus.mp_stuck_bits = 0x10U;
    for (uint8_t i = 0U; i < dp::ChargerSuspendAfterTicks; ++i)
        tick();
    assert(state.charger_mode == dp::ChargerMode::Suspended && state.charger_control_result == hal::VerifyError);
}
/* The source decides the input limit: a PD contract, else the Type-C advertisement, else USB 2.0's 500 mA. */
static void sourceLimit() {
    // HUSB238 Register Information Rev 1.1 Tables 2/3; decoded at the adapter, not in DataProc.
    {
        FakeI2cBus source_bus;
        hal::Hc32PowerDevices devices(source_bus);
        struct Case {
            uint8_t pd;
            uint8_t type_c;
            uint16_t milliamps;
        };
        constexpr Case cases[] = {{0x34U, 0x40U, 1500U}, {0x6FU, 0x40U, 5000U}, {0x00U, 0x40U, 500U},
                                  {0x00U, 0x43U, 3000U}, {0x7AU, 0x41U, 1500U}, {0x00U, 0x42U, 2400U}};
        hal::SourceContract contract{};
        source_bus.husb_result = hal::Ok;
        for (const auto& test : cases) {
            source_bus.husb_regs = {test.pd, test.type_c};
            assert(devices.readSource(&contract) == hal::Ok);
            assert(contract.current_limit_ma == test.milliamps);
            assert(contract.diagnostics.pd_status0 == test.pd && contract.diagnostics.pd_status1 == test.type_c);
        }
        source_bus.husb_result = hal::AddressNack;
        assert(devices.readSource(&contract) == hal::AddressNack && contract.current_limit_ma == 2400U);
        assert(contract.diagnostics.pd_status0 == 0U && contract.diagnostics.pd_status1 == 0x42U);
        assert(devices.readSource(nullptr) == hal::InvalidArgument);
    }
    // The input limit is the fixed setting: a PD contract, a source change or a failed HUSB238 read never moves it.
    DataBroker broker;
    Store store;
    dp::SettingsNode settings(store);
    FakeI2cBus bus;
    bus.probe_results[1] = hal::AddressNack;
    bus.husb_result = hal::Ok;
    bus.husb_regs = {0x34U, 0x40U};
    assert(settings.init(broker));
    hal::Hc32PowerDevices devices(bus);
    dp::PowerNode power(devices);
    TestDataNode sub;
    assert(power.init(broker, 0U));
    assert(sub.init(broker, "sub") == DataNode::RES_OK && dp::Power::subscribe(sub) == DataNode::RES_OK);
    dp::PowerState state{};
    assert(dp::Power::pull(sub, state) == DataNode::RES_OK);
    assert(state.source_limit_ma == 0U && state.input_limit_ma == 1500U && bus.mp_regs[0x00] == 30U);
    assert(bus.mp_regs[0x0F] == 30U); // IIN_LIM2 matches, so the two-level limit cannot exceed it
    bus.sbs = true;
    bus.read_result = hal::AddressNack;
    bus.sbs_absent_address = hal::BQ40Z50::DefaultAddress;
    bus.sbs_fail_reg = 0x03;
    bus.husb_regs = {0x00U, 0x40U};
    bus.husb_result = hal::AddressNack;
    (void)broker.handleTimers(dp::BatteryPeriodMs);
    assert(dp::Power::pull(sub, state) == DataNode::RES_OK);
    assert(state.source_limit_ma == 0U && state.input_limit_ma == 1500U && bus.mp_regs[0x00] == 30U);
    // Steady state is read-only: a matching read-back writes nothing.
    const unsigned writes = bus.mp_writes;
    bus.mp_regs[0x24] = 0xC0U; // junction code in bits 15:6
    bus.mp_regs[0x25] = 0x80U;
    (void)broker.handleTimers(2U * dp::BatteryPeriodMs);
    assert(dp::Power::pull(sub, state) == DataNode::RES_OK);
    assert(bus.mp_writes == writes);
    assert(state.charger_configuration_result == hal::Ok
           && state.charger_configuration.input_current_limit_code == 30U);
    assert(state.charger_configuration.secondary_input_current_limit_code == 30U);
    assert(state.charger_configuration.junction_temperature_code == 0x80C0U);
    // A register that lost its value (charger reset) is rewritten once.
    bus.mp_regs[0x00] = 9U;
    (void)broker.handleTimers(3U * dp::BatteryPeriodMs);
    assert(dp::Power::pull(sub, state) == DataNode::RES_OK);
    assert(bus.mp_regs[0x00] == 30U && bus.mp_writes == writes + 1U);
}
/* The charged pack's request, capped by the settings and the 8.4 V ceiling, is written before charging is enabled. */
static void chargeLimits() {
    DataBroker broker;
    Store store;
    dp::SettingsNode settings(store);
    FakeI2cBus bus;
    bus.probe_results[1] = hal::AddressNack;
    assert(settings.init(broker));
    hal::Hc32PowerDevices devices(bus);
    dp::PowerNode power(devices);
    TestDataNode sub;
    assert(power.init(broker, 0U));
    assert(sub.init(broker, "sub") == DataNode::RES_OK && dp::Power::subscribe(sub) == DataNode::RES_OK);
    bus.sbs = true;
    bus.read_result = hal::AddressNack;
    bus.expected_address = hal::BQ40Z50::DefaultAddress;
    bus.sbs_absent_address = hal::BQ40Z50::AlternateAddress;
    bus.sbs_words[0x15] = 8200U; // ChargingVoltage
    bus.sbs_words[0x14] = 2000U; // ChargingCurrent
    bus.husb_result = hal::Ok;
    bus.husb_regs = {0x3AU, 0x40U}; // PD 12 V / 3 A contract, attached
    bus.mp_regs[0x00] = 0x1EU;      // V1.1 OTP defaults: 1.5 A input, 1 A charge, 8.4 V with VRECH_OS kept
    bus.mp_regs[0x02] = 0x14U;
    bus.mp_regs[0x04] = 0x4FU;
    bus.mp_regs[0x08] = 0x16U;
    uint32_t now = 0U;
    dp::PowerState state{};
    const auto tick = [&]() {
        now += dp::BatteryPeriodMs;
        (void)broker.handleTimers(now);
        assert(dp::Power::pull(sub, state) == DataNode::RES_OK);
    };
    tick();
    // Defaults allow the pack's own 8.2 V / 2.0 A request.
    assert(state.charge_allowed && state.charge_target_mv == 8200U && state.charge_target_ma == 2000U);
    assert(bus.mp_regs[0x04] == ((8200U - 7425U) / 25U << 1U | 1U) && bus.mp_regs[0x02] == 40U);
    assert(bus.mp_regs[0x00] == 30U && bus.mp_regs[0x08] == 0x16U);
    // Settings cap the request; the 8.4 V ceiling caps a pack that asks for more.
    assert(settings.set(dp::ChargeCurrentKey, 1210) == dp::SettingResult::Ok);
    assert(settings.set(dp::InputCurrentKey, 1000) == dp::SettingResult::Ok);
    bus.sbs_words[0x15] = 8700U;
    tick();
    assert(state.charge_target_mv == 8400U && state.charge_target_ma == 1210U);
    assert(bus.mp_regs[0x04] == ((8400U - 7425U) / 25U << 1U | 1U) && bus.mp_regs[0x02] == 24U);
    assert(bus.mp_regs[0x00] == 20U);
    // A replug restores the OTP defaults; the next tick writes the limits again.
    bus.mp_regs[0x02] = 0x14U;
    tick();
    assert(bus.mp_regs[0x02] == 24U);
    // charge_enable=0, a zero request or a stop-charge alarm turn CHG_EN off but keep the DC/DC running.
    assert(settings.set(dp::ChargeEnableKey, 0) == dp::SettingResult::Ok);
    tick();
    assert(!state.charge_allowed && state.charge_target_ma == 0U && bus.mp_regs[0x08] == 0x06U);
    assert(settings.set(dp::ChargeEnableKey, 1) == dp::SettingResult::Ok);
    tick();
    assert(state.charge_allowed && bus.mp_regs[0x08] == 0x16U);
    bus.sbs_words[0x14] = 0U;
    tick();
    assert(!state.charge_allowed && bus.mp_regs[0x08] == 0x06U);
    bus.sbs_words[0x14] = 2000U;
    bus.sbs_words[0x16] = 0x4000U; // TCA
    tick();
    assert(!state.charge_allowed && bus.mp_regs[0x08] == 0x06U);
    bus.sbs_words[0x16] = 0U;
    // A limit that does not take leaves charging off.
    bus.mp_stuck_bits = 0x01U;
    bus.mp_regs[0x02] = 0U;
    tick();
    assert(state.charger_control_result == hal::VerifyError && (bus.mp_regs[0x08] & 0x10U) == 0U);
    bus.mp_stuck_bits = 0U;
    tick();
    assert(state.charge_allowed && (bus.mp_regs[0x08] & 0x10U) != 0U);
    // Input-limit failures must stop an active charger, including explicit stop requests and alarms.
    for (unsigned reason = 0U; reason < 4U; ++reason) {
        assert(settings.set(dp::InputCurrentKey, 1500) == dp::SettingResult::Ok);
        assert(settings.set(dp::ChargeEnableKey, 1) == dp::SettingResult::Ok);
        bus.sbs_words[0x14] = 2000U;
        bus.sbs_words[0x16] = 0U;
        bus.mp_stuck_bits = 0U;
        tick();
        assert((bus.mp_regs[0x08] & 0x10U) != 0U);
        if (reason == 1U)
            assert(settings.set(dp::ChargeEnableKey, 0) == dp::SettingResult::Ok);
        if (reason == 2U)
            bus.sbs_words[0x14] = 0U;
        if (reason == 3U)
            bus.sbs_words[0x16] = 0x4000U;
        assert(settings.set(dp::InputCurrentKey, 1000) == dp::SettingResult::Ok);
        bus.mp_stuck_bits = 0x01U;
        tick();
        assert(state.charger_control_result == hal::VerifyError);
        assert((bus.mp_regs[0x08] & 0x10U) == 0U);
        assert(state.charge_allowed == (reason == 0U));
    }
    bus.mp_stuck_bits = 0U;
    bus.sbs_words[0x16] = 0U;
    bus.sbs_words[0x14] = 2000U;
    // Explicit disable survives a failed pack read, the full suspend/wake cycle and an input-limit error.
    assert(settings.set(dp::ChargeEnableKey, 0) == dp::SettingResult::Ok);
    tick();
    bus.sbs_fail_reg = 0x03;
    assert(settings.set(dp::InputCurrentKey, 1500) == dp::SettingResult::Ok);
    bus.mp_stuck_bits = 0x01U;
    tick();
    assert(state.charger_control_result == hal::VerifyError && (bus.mp_regs[0x08] & 0x10U) == 0U);
    bus.mp_stuck_bits = 0U;
    bool woke = false;
    for (unsigned i = 0U; i < dp::ChargerSuspendAfterTicks + dp::ChargerWakeIntervalTicks + dp::ChargerWakeWindowTicks;
         ++i) {
        tick();
        woke = woke || state.charger_mode == dp::ChargerMode::WakeProbe;
        assert(!state.charge_allowed && (bus.mp_regs[0x08] & 0x10U) == 0U);
        assert(state.charger_control_result == hal::Ok);
    }
    assert(woke && state.charger_mode == dp::ChargerMode::Suspended);
    bus.sbs_fail_reg = -1;
    assert(settings.set(dp::ChargeEnableKey, 1) == dp::SettingResult::Ok);
    // A stale high pre-charge setting must be lowered; termination current is independent and stays intact.
    bus.mp_regs[0x03] = 0xF2U;
    for (const int32_t limit : {100, 179, 180, 199, 240}) {
        assert(settings.set(dp::ChargeCurrentKey, limit) == dp::SettingResult::Ok);
        tick();
        assert(state.charge_allowed == (limit >= 180));
        assert(((bus.mp_regs[0x08] & 0x10U) != 0U) == (limit >= 180));
        if (limit >= 180) {
            assert(bus.mp_regs[0x03] == 0x32U);
            assert(bus.mp_regs[0x02] * 50U <= static_cast<uint32_t>(limit));
        }
    }
    // Pack recommendations below the hardware pre-charge minimum also stop charging.
    bus.sbs_words[0x14] = 179U;
    tick();
    assert(!state.charge_allowed && (bus.mp_regs[0x08] & 0x10U) == 0U);
    bus.sbs_words[0x14] = 2000U;
    bus.mp_regs[0x03] = 0xF2U;
    bus.mp_stuck_bits = 0x40U;
    tick();
    assert(state.charger_control_result == hal::VerifyError && (bus.mp_regs[0x08] & 0x10U) == 0U);
    bus.mp_stuck_bits = 0U;
    tick();
    assert(state.charge_allowed && bus.mp_regs[0x03] == 0x32U && (bus.mp_regs[0x08] & 0x10U) != 0U);
    // A low current cap must not be bypassed by the no-pack wake path either.
    assert(settings.set(dp::ChargeCurrentKey, 100) == dp::SettingResult::Ok);
    bus.sbs_fail_reg = 0x03;
    for (unsigned i = 0U; i < dp::ChargerSuspendAfterTicks + dp::ChargerWakeIntervalTicks + 1U; ++i) {
        tick();
        assert((bus.mp_regs[0x08] & 0x10U) == 0U);
    }
}
/* The J2 pack, charger status and PG determine the battery display. */
static void batteryLed() {
    dp::PowerState power{};
    dp::ChargerState charger{};
    power.bus_init_result = hal::Ok;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Idle);
    power.battery_status_result[0] = hal::AddressNack;
    power.battery_status_result[1] = hal::AddressNack;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::NoPack);
    power.battery_status_result[0] = hal::Ok;
    power.battery_telemetry[0].relative_soc_percent = 100U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Level4);
    power.battery_telemetry[0].relative_soc_percent = 80U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Level4);
    power.battery_telemetry[0].relative_soc_percent = 79U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Level3);
    power.battery_telemetry[0].relative_soc_percent = 60U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Level3);
    power.battery_telemetry[0].relative_soc_percent = 59U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Level2);
    power.battery_telemetry[0].relative_soc_percent = 40U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Level2);
    power.battery_telemetry[0].relative_soc_percent = 39U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Level1);
    power.battery_telemetry[0].relative_soc_percent = 21U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Level1);
    power.battery_telemetry[0].relative_soc_percent = 20U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Low);
    power.battery_telemetry[0].relative_soc_percent = 9U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Critical);
    power.battery_telemetry[0].relative_soc_percent = 85U;
    power.battery_telemetry[0].current_ma = 21;
    assert(dp::batteryLedMode(power, charger)
           == dp::BatteryLedMode::SlowCharging); // Charger read pending, charging wins.
    power.charger_status_result = hal::Ok;
    power.charger_telemetry.status_flags = 0x08U; // CHG_STAT = 2, fast charge.
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::FastCharging);
    power.battery_telemetry[0].current_ma = 0;
    charger.valid = true;
    charger.power_good = true;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::FastCharging);
    power.charger_status_result = hal::AddressNack;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::SlowCharging); // Ignore stale fast-charge flags.
    power.charger_status_result = hal::Ok;
    power.charger_telemetry.status_flags = 0x04U; // CHG_STAT = 1, pre-charge.
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::SlowCharging);
    power.charger_telemetry.status_flags = 0x00U; // CHG_STAT = 0, no charge with PG asserted.
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::SlowCharging);
    power.charger_telemetry.status_flags = 0x0CU; // CHG_STAT = 3, charge done.
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Full);
    power.charger_status_result = hal::AddressNack;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::SlowCharging); // Ignore stale charge-done flags.
    power.battery_telemetry[0].status_flags = 0x0020U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Full);
    // The output-only pack is never shown: a low or absent 0x0C pack does not change the J2 pattern.
    power.battery_status_result[1] = hal::Ok;
    power.battery_telemetry[1].relative_soc_percent = 5U;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::Full);
    power.battery_status_result[0] = hal::AddressNack;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::NoPack);
    power.battery_status_result[0] = hal::Ok;
    power.bus_init_result = hal::InitError;
    assert(dp::batteryLedMode(power, charger) == dp::BatteryLedMode::NoPack);
}
/* V1.1 1216: packs and HUSB238 on the battery bus, MP2762A alone on the charger bus. */
static void splitBuses() {
    struct DiagBus final : hal::I2cBus {
        hal::Status init_result = hal::Ok;
        unsigned inits = 0U;
        std::array<uint8_t, 4> probes{};
        unsigned probe_count = 0U;
        uint32_t recovery_count = 0U;
        int recovery_error = 0;
        uint32_t trigger = 0U;
        hal::Status init() override {
            ++inits;
            return init_result;
        }
        hal::Status probe(uint8_t address) override {
            assert(probe_count < probes.size());
            probes[probe_count++] = address;
            return hal::Ok;
        }
        hal::Status write(uint8_t, const uint8_t*, uint32_t) override {
            return hal::Ok;
        }
        hal::Status readReg(uint8_t, uint8_t, uint8_t*, uint32_t) override {
            return hal::Ok;
        }
        uint32_t recoveries() override {
            return recovery_count;
        }
        int lastRecoveryError() override {
            return recovery_error;
        }
        uint32_t faultTrigger() override {
            return trigger;
        }
    };
    DiagBus battery;
    DiagBus charger;
    hal::Hc32PowerDevices devices(battery, charger);
    assert(devices.init() == hal::Ok && battery.inits == 1U && charger.inits == 1U);
    assert(devices.probe(hal::BatterySlot::Default) == hal::Ok
           && devices.probe(hal::BatterySlot::Alternate) == hal::Ok);
    assert(devices.probeSource() == hal::Ok && devices.probeCharger() == hal::Ok);
    assert(battery.probe_count == 3U && charger.probe_count == 1U);
    assert((battery.probes == std::array<uint8_t, 4>{0x0BU, 0x0CU, 0x08U, 0x00U}));
    assert(charger.probes[0] == hal::MP2762A::Address);
    // Either bus failing init is reported; the battery bus wins when both fail.
    charger.init_result = hal::InitError;
    assert(devices.init() == hal::InitError);
    battery.init_result = hal::BusBusy;
    assert(devices.init() == hal::BusBusy);
    // Diagnostics: recoveries add up; the battery bus is reported first, else the charger bus.
    battery.recovery_count = 2U;
    charger.recovery_count = 3U;
    charger.recovery_error = -6;
    charger.trigger = 0x5CF90000U;
    assert(devices.recoveries() == 5U && devices.lastRecoveryError() == -6 && devices.busFaultTrigger() == 0x5CF90000U);
    battery.recovery_error = -7;
    battery.trigger = 0x0BF90000U;
    assert(devices.lastRecoveryError() == -7 && devices.busFaultTrigger() == 0x0BF90000U);
    // One shared bus (V1.0 boards) is initialised and counted once.
    DiagBus shared;
    shared.recovery_count = 4U;
    hal::Hc32PowerDevices single(shared);
    assert(single.init() == hal::Ok && shared.inits == 1U && single.recoveries() == 4U);
}
int main() {
    batteryLed();
    batteryRefresh();
    chargerSuspend();
    chargeLimits();
    sourceLimit();
    splitBuses();
    check(hal::Ok, hal::Ok);
    check(hal::AddressNack, hal::Ok);
    check(hal::NotReady, hal::InitError);
    return 0;
}
