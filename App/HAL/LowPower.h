#ifndef APP_HAL_LOWPOWER_H
#define APP_HAL_LOWPOWER_H

#include <cstdint>

namespace hal {
inline constexpr uint32_t WakeNone = 0U;
inline constexpr uint32_t WakeTimer = 1U << 0;
inline constexpr uint32_t WakeButton = 1U << 1;
inline constexpr uint32_t WakePowerGood = 1U << 2;
inline constexpr uint32_t WakeOther = 1U << 3;
inline constexpr uint32_t WakeFailed = 1U << 7;

/** Main-loop-only low-power Stop contract; callers own the implementation. */
class LowPower {
  public:
    virtual bool init() = 0;
    virtual bool buttonActive() const = 0;
    virtual uint32_t stop(uint32_t sleep_ms) = 0;
    virtual uint32_t lastSleepMs() const = 0;

  protected:
    ~LowPower() = default;
};
} // namespace hal

#endif
