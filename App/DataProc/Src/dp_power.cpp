#include "DataProc.h"
#include "core_debug.h"

namespace dp {
bool PowerNode::init(DataBroker& broker, uint32_t now_ms) {
    if (DataNode::init(broker, names::Power, EVENT_PULL | EVENT_TIMER | EVENT_PUBLISH) != RES_OK)
        return false;
    // Settings come from FlashDB at startup and from host CONFIG_SET later; both arrive as Settings publications.
    if (subscribe(SettingsName) == RES_OK)
        (void)pull(SettingsName, &settings_, sizeof(settings_));
    state_.bus_init_result = devices_.init();
    state_.battery_default_probe_result = devices_.probe(hal::BatterySlot::Default);
    state_.battery_alternate_probe_result = devices_.probe(hal::BatterySlot::Alternate);
    state_.source_probe_result = devices_.probeSource();
    state_.charger_probe_result = devices_.probeCharger();
    state_.battery_alternate_identity_result =
        state_.battery_alternate_probe_result == hal::Ok
            ? devices_.readIdentity(hal::BatterySlot::Alternate, &state_.battery_alternate_identity)
            : state_.battery_alternate_probe_result;
    CORE_DEBUG_PRINTF("bus=%d battery_default=%d battery_alternate=%d source=%d charger=%d identity=%d",
                      state_.bus_init_result, state_.battery_default_probe_result,
                      state_.battery_alternate_probe_result, state_.source_probe_result, state_.charger_probe_result,
                      state_.battery_alternate_identity_result);
    if (state_.bus_init_result == hal::Ok) {
        // The battery-powered charge board keeps the MP2762A alive, so the fixed input limit is written once here and
        // afterwards only when the read-back differs. HUSB238 is not consulted: its reads failed under charge load
        // and each failure swung the input limit, which in turn disturbed I2C2 (HIL 2026-12-06).
        updateInputLimit();
        state_.charger_control_result = devices_.setInputCurrentLimit(state_.input_limit_ma);
        // Packs may be inserted after startup, so both addresses are polled regardless of the init probe.
        startTimer(BatteryPeriodMs, now_ms);
    }
    return true;
}
void PowerNode::refreshDevices() {
    for (unsigned i = 0U; i < BatteryCount; ++i) {
        state_.battery_status_result[i] = devices_.readBattery(BatterySlots[i], &state_.battery_telemetry[i]);
    }
    state_.charger_status_result = devices_.readCharger(&state_.charger_telemetry);
    // Read before control: a matching configuration means no write this tick, so steady state is read-only.
    state_.charger_configuration_result = devices_.readChargerConfiguration(&state_.charger_configuration);
    config_written_ = false;
    updateChargerMode();
    // Read back after a write so telemetry shows what the charger actually holds.
    if (config_written_)
        state_.charger_configuration_result = devices_.readChargerConfiguration(&state_.charger_configuration);
    const uint32_t recoveries = devices_.recoveries();
    state_.bus_fault_trigger = devices_.busFaultTrigger();
    if (recoveries != state_.bus_recoveries)
        CORE_DEBUG_PRINTF("bus recovered, total=%lu last_error=%d trigger=0x%08lx",
                          static_cast<unsigned long>(recoveries), devices_.lastRecoveryError(),
                          static_cast<unsigned long>(state_.bus_fault_trigger));
    state_.bus_recoveries = recoveries;
    ++refresh_count_;
}
void PowerNode::updateInputLimit() {
    // Fixed by settings; the MP2762A's own input-voltage regulation protects a weak source. source_limit_ma stays 0
    // (unknown) because the HUSB238 is no longer read at runtime.
    state_.input_limit_ma = static_cast<uint16_t>(settingValue(settings_, InputCurrentKey));
}
bool PowerNode::chargerHolds(bool suspend, bool charge, uint16_t voltage_mv, uint16_t current_ma) const {
    // Register encodings follow hal::MP2762A (datasheet Rev 1.1): 50 mA/LSB in bits 6:0, VBATT_REG in bits 6:1.
    constexpr uint8_t SuspEn = 0x08U;
    constexpr uint8_t ChgEn = 0x10U;
    constexpr uint8_t CodeMask = 0x7FU;
    const auto step50 = [](uint16_t ma) {
        return static_cast<uint8_t>(ma / 50U > CodeMask ? CodeMask : ma / 50U);
    };
    if (state_.charger_configuration_result != hal::Ok || state_.charger_control_result != hal::Ok)
        return false;
    const auto& config = state_.charger_configuration;
    const uint8_t control = suspend ? SuspEn : charge ? ChgEn : 0U;
    if ((config.control_flags & (SuspEn | ChgEn)) != control)
        return false;
    if (suspend)
        return true;
    const uint8_t input = step50(state_.input_limit_ma);
    if ((config.input_current_limit_code & CodeMask) != input
        || (config.secondary_input_current_limit_code & CodeMask) != input)
        return false;
    if (!charge)
        return true;
    if (voltage_mv != 0U
        && (config.charge_voltage_code & 0x7EU)
               != static_cast<uint8_t>(((voltage_mv - hal::PowerDevices::MinChargeVoltageMv) / 25U) << 1U))
        return false;
    return (config.charge_current_code & CodeMask) == step50(current_ma);
}
void PowerNode::updateChargerMode() {
    // Only the J2 pack is charged; the output-only pack must not keep the charger awake.
    const bool present = state_.battery_status_result[ChargedPackSlot] == hal::Ok;
    const ChargerMode previous = state_.charger_mode;
    if (present) {
        state_.charger_mode = ChargerMode::Active;
        charger_ticks_ = 0U;
    } else {
        ++charger_ticks_;
        const uint8_t limit = previous == ChargerMode::Active      ? ChargerSuspendAfterTicks
                              : previous == ChargerMode::Suspended ? ChargerWakeIntervalTicks
                                                                   : ChargerWakeWindowTicks;
        if (charger_ticks_ >= limit) {
            state_.charger_mode = previous == ChargerMode::Suspended ? ChargerMode::WakeProbe : ChargerMode::Suspended;
            charger_ticks_ = 0U;
        }
    }
    // Targets are evaluated every tick, but registers are written only when the read-back differs.
    updateInputLimit();
    if (present) {
        state_.charger_control_result = applyChargeLimits();
    } else {
        // Wake the sleeping pack only when settings permit charging; no pack request is available yet.
        state_.charge_allowed = false;
        state_.charge_target_mv = 0U;
        state_.charge_target_ma = 0U;
        const bool suspend = state_.charger_mode == ChargerMode::Suspended;
        const auto current = static_cast<uint16_t>(settingValue(settings_, ChargeCurrentKey));
        const bool charge =
            settingValue(settings_, ChargeEnableKey) != 0 && current >= hal::PowerDevices::MinChargeCurrentMa;
        if (chargerHolds(suspend, charge, 0U, current)) {
            state_.charger_control_result = hal::Ok;
            logMode(previous);
            return;
        }
        config_written_ = true;
        // Stop before unrelated writes; a failed input-limit write must never bypass an explicit disable.
        const hal::Status stop_result = suspend || !charge ? devices_.setChargerState(suspend, false) : hal::Ok;
        state_.charger_control_result = suspend ? hal::Ok : devices_.setInputCurrentLimit(state_.input_limit_ma);
        if (stop_result != hal::Ok)
            state_.charger_control_result = stop_result;
        if (state_.charger_control_result == hal::Ok && !suspend && charge) {
            state_.charger_control_result = devices_.setChargeCurrent(current);
            if (state_.charger_control_result == hal::Ok)
                state_.charger_control_result = devices_.setChargerState(false, true);
        }
        if (state_.charger_control_result != hal::Ok)
            (void)devices_.setChargerState(suspend, false);
    }
    logMode(previous);
}
void PowerNode::logMode(ChargerMode previous) const {
    if (state_.charger_mode != previous)
        CORE_DEBUG_PRINTF("charger mode %u->%u result=%d", static_cast<unsigned>(previous),
                          static_cast<unsigned>(state_.charger_mode), state_.charger_control_result);
}
hal::Status PowerNode::applyChargeLimits() {
    // Battery status alarms that require charging to stop: overcurrent, overtemperature and termination alarms.
    constexpr uint16_t StopChargeAlarms = 0x8000U | 0x4000U | 0x1000U;
    const auto& pack = state_.battery_telemetry[ChargedPackSlot];
    const auto clamp = [](uint32_t value, int32_t limit) {
        return static_cast<uint16_t>(limit > 0 && value > static_cast<uint32_t>(limit) ? static_cast<uint32_t>(limit)
                                                                                       : value);
    };
    const uint16_t voltage =
        clamp(clamp(pack.requested_voltage_mv, settingValue(settings_, ChargeVoltageKey)), ChargeVoltageCeilingMv);
    const uint16_t current = clamp(pack.requested_current_ma, settingValue(settings_, ChargeCurrentKey));
    const bool allowed =
        settingValue(settings_, ChargeEnableKey) != 0 && current >= hal::PowerDevices::MinChargeCurrentMa
        && voltage >= hal::PowerDevices::MinChargeVoltageMv && (pack.status_flags & StopChargeAlarms) == 0U;
    if (allowed != state_.charge_allowed || voltage != state_.charge_target_mv || current != state_.charge_target_ma)
        CORE_DEBUG_PRINTF("charge allowed=%u target=%umV/%umA request=%umV/%umA status=0x%04x", allowed ? 1U : 0U,
                          static_cast<unsigned>(voltage), static_cast<unsigned>(current),
                          static_cast<unsigned>(pack.requested_voltage_mv),
                          static_cast<unsigned>(pack.requested_current_ma), static_cast<unsigned>(pack.status_flags));
    state_.charge_allowed = allowed;
    state_.charge_target_mv = allowed ? voltage : 0U;
    state_.charge_target_ma = allowed ? current : 0U;
    if (chargerHolds(false, allowed, voltage, current))
        return hal::Ok;
    config_written_ = true;
    if (!allowed) {
        const hal::Status stop_result = devices_.setChargerState(false, false);
        const hal::Status input_result = devices_.setInputCurrentLimit(state_.input_limit_ma);
        return stop_result != hal::Ok ? stop_result : input_result;
    }
    hal::Status result = devices_.setInputCurrentLimit(state_.input_limit_ma);
    // Apply both fast-charge and pre-charge limits before charging is (re)enabled.
    if (result == hal::Ok)
        result = devices_.setChargeVoltage(voltage);
    if (result == hal::Ok)
        result = devices_.setChargeCurrent(current);
    if (result == hal::Ok)
        result = devices_.setChargerState(false, true);
    if (result != hal::Ok)
        (void)devices_.setChargerState(false, false);
    return result;
}
BatteryLedMode batteryLedMode(const PowerState& power, const ChargerState& charger) {
    constexpr uint16_t FullyCharged = 0x0020U; // BatteryStatus FC
    // MP2762A datasheet, REG13h CHG_STAT (bits 3:2).
    constexpr uint8_t ChargeStateMask = 0x0CU;
    constexpr unsigned ChargeStateShift = 2U;
    constexpr unsigned FastCharge = 2U;
    constexpr unsigned ChargeDone = 3U;
    constexpr int16_t ChargingThresholdMa = 20;
    constexpr uint16_t LowPercent = 20U;
    constexpr uint16_t CriticalPercent = 10U;
    constexpr uint16_t Level2Percent = 40U;
    constexpr uint16_t Level3Percent = 60U;
    constexpr uint16_t Level4Percent = 80U;
    if (power.bus_init_result != hal::Ok)
        return BatteryLedMode::NoPack;
    // The LEDs describe the J2 pack only; the output-only pack at 0x0C is not shown.
    const hal::Status result = power.battery_status_result[ChargedPackSlot];
    const bool pending = result == hal::NotReady;
    const bool present = result == hal::Ok;
    const auto& pack = power.battery_telemetry[ChargedPackSlot];
    const bool charging = present && pack.current_ma > ChargingThresholdMa;
    const bool full = present && (pack.status_flags & FullyCharged) != 0U;
    const uint16_t soc = present ? pack.relative_soc_percent : 100U;
    // Wait for the first pack refresh before selecting a battery pattern.
    if (!present)
        return pending ? BatteryLedMode::Idle : BatteryLedMode::NoPack;
    if (charging || (charger.valid && charger.power_good)) {
        const bool charger_read_ok = power.charger_status_result == hal::Ok;
        const unsigned charge_state = (power.charger_telemetry.status_flags & ChargeStateMask) >> ChargeStateShift;
        if (full || (charger_read_ok && charge_state == ChargeDone))
            return BatteryLedMode::Full;
        return charger_read_ok && charge_state == FastCharge ? BatteryLedMode::FastCharging
                                                             : BatteryLedMode::SlowCharging;
    }
    if (soc < CriticalPercent)
        return BatteryLedMode::Critical;
    if (soc <= LowPercent)
        return BatteryLedMode::Low;
    if (soc >= Level4Percent)
        return BatteryLedMode::Level4;
    if (soc >= Level3Percent)
        return BatteryLedMode::Level3;
    if (soc >= Level2Percent)
        return BatteryLedMode::Level2;
    return BatteryLedMode::Level1;
}
int PowerNode::onEvent(EventParam* event) {
    if (event && event->event == EVENT_TIMER) {
        refreshDevices();
        return RES_OK;
    }
    // New settings take effect on the next 1 s tick, which also re-applies them after a charger reset.
    if (event && event->event == EVENT_PUBLISH && event->tran && std::strcmp(event->tran->getID(), SettingsName) == 0)
        return readPayload(event, settings_);
    return ValueNode::onEvent(event);
}
} // namespace dp
