#ifndef APP_HAL_HC32LOWPOWER_H
#define APP_HAL_HC32LOWPOWER_H

#include "LowPower.h"

namespace hal {
class Hc32LowPower final : public LowPower {
  public:
    static constexpr uint32_t MaxSleepMs = 47600U;

    bool init() override;
    bool buttonActive() const override;
    uint32_t stop(uint32_t sleep_ms) override;
    uint32_t lastSleepMs() const override;

    /** Returns true once the wake timers have a selected clock. */
    bool pollClock() const;
    /** Returns true when both wake timers use XTAL32. */
    bool xtal32Active() const;
    /** Returns the startup SRAM status before clearing the SRAM check and NMI flags. */
    uint32_t captureSramCheckAtBoot() const;
    /** Returns the number of Stop attempts that found disabled SRAM check flags. */
    uint32_t sramCheckErrors() const;
    /** Returns the BSP Stop failure code from the last attempt. */
    uint32_t lastFailCause() const;
};
} // namespace hal

#endif
