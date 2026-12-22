#ifndef APP_HAL_I2CBUS_H
#define APP_HAL_I2CBUS_H
#include <cstdint>
#include "Status.h"

namespace hal {
/** Callers own the bus and devices and must not delete through the base class. */
class I2cBus {
  public:
    virtual Status init() = 0;
    virtual Status probe(uint8_t address) = 0;
    virtual Status write(uint8_t address, const uint8_t* data, uint32_t length) = 0;
    virtual Status readReg(uint8_t address, uint8_t reg, uint8_t* data, uint32_t length) = 0;
    /** Bus clears performed after a transfer could not START; 0 for buses without recovery. */
    virtual uint32_t recoveries() {
        return 0U;
    }
    /** Platform error from the latest recovery attempt, or 0 on success or if unavailable. */
    virtual int lastRecoveryError() {
        return 0;
    }
    /** Platform-packed START failure that last faulted the bus and the failure before it; 0 if none or unavailable. */
    virtual uint32_t faultTrigger() {
        return 0U;
    }

  protected:
    ~I2cBus() = default;
};

} // namespace hal

#endif
