#ifndef APP_HAL_HC32I2CBUS_H
#define APP_HAL_HC32I2CBUS_H

#include "I2cBus.h"

namespace hal {
/** One board I2C bus; values match bsp_i2c_bus_t so the BSP header stays out of App headers. */
enum class Hc32I2cBusId : uint8_t {
    Battery = 0U, // BQ40Z50 packs and HUSB238
    Charger = 1U, // MP2762A
};

class Hc32I2cBus final : public I2cBus {
  public:
    explicit constexpr Hc32I2cBus(Hc32I2cBusId id) : id_(id) {}

    Status init() override;
    Status probe(uint8_t address) override;
    Status write(uint8_t address, const uint8_t* data, uint32_t length) override;
    Status readReg(uint8_t address, uint8_t reg, uint8_t* data, uint32_t length) override;
    uint32_t recoveries() override;
    /** Return the BSP recovery result for diagnostics. */
    int lastRecoveryError() override;
    /** Return bsp_i2c_fault_trigger() for diagnostics. */
    uint32_t faultTrigger() override;

  private:
    Hc32I2cBusId id_;
};
} // namespace hal

#endif
