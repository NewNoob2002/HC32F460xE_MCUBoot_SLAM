#ifndef APP_HAL_HC32POWERDEVICES_H
#define APP_HAL_HC32POWERDEVICES_H

#include "PowerDevices.h"

namespace hal {
class I2cBus;

class Hc32PowerDevices final : public PowerDevices {
  public:
    /** Battery packs and HUSB238 on battery_bus, MP2762A on charger_bus; both may name the same bus. */
    constexpr Hc32PowerDevices(I2cBus& battery_bus, I2cBus& charger_bus)
        : battery_bus_(battery_bus), charger_bus_(charger_bus) {}
    explicit constexpr Hc32PowerDevices(I2cBus& bus) : Hc32PowerDevices(bus, bus) {}

    Status init() override;
    Status probe(BatterySlot slot) override;
    Status probeSource() override;
    Status probeCharger() override;
    Status readIdentity(BatterySlot slot, BatteryIdentity* identity) override;
    Status readBattery(BatterySlot slot, BatteryTelemetry* telemetry) override;
    Status readSource(SourceContract* contract) override;
    Status readCharger(ChargerTelemetry* telemetry) override;
    Status readChargerConfiguration(ChargerConfiguration* configuration) override;
    Status setInputCurrentLimit(uint16_t milliamps) override;
    Status setChargeVoltage(uint16_t millivolts) override;
    Status setChargeCurrent(uint16_t milliamps) override;
    Status setChargerState(bool suspended, bool charge) override;
    /** Recoveries summed over both buses. */
    uint32_t recoveries() override;
    /** Battery bus diagnostics, or the charger bus when the battery bus reports none. */
    int lastRecoveryError() override;
    uint32_t busFaultTrigger() override;

  private:
    bool split() const {
        return &battery_bus_ != &charger_bus_;
    }
    I2cBus& battery_bus_;
    I2cBus& charger_bus_;
};
} // namespace hal

#endif
