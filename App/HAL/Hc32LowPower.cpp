#include "Hc32LowPower.h"

#include "bsp_low_power.h"

static_assert(hal::Hc32LowPower::MaxSleepMs == BSP_LOW_POWER_MAX_SLEEP_MS,
              "Hc32LowPower::MaxSleepMs must match BSP_LOW_POWER_MAX_SLEEP_MS");

namespace {
uint32_t mapWakeBits(uint32_t bsp_bits) {
    uint32_t wake = hal::WakeNone;
    if ((bsp_bits & BSP_WAKE_TIMER) != 0U)
        wake |= hal::WakeTimer;
    if ((bsp_bits & BSP_WAKE_BUTTON) != 0U)
        wake |= hal::WakeButton;
    if ((bsp_bits & BSP_WAKE_POWER_GOOD) != 0U)
        wake |= hal::WakePowerGood;
    if ((bsp_bits & BSP_WAKE_OTHER) != 0U)
        wake |= hal::WakeOther;
    if ((bsp_bits & BSP_WAKE_FAILED) != 0U)
        wake |= hal::WakeFailed;
    if (bsp_bits != BSP_WAKE_NONE && wake == hal::WakeNone)
        wake |= hal::WakeOther;
    return wake;
}
} // namespace

namespace hal {
bool Hc32LowPower::init() {
    return bsp_low_power_init();
}

bool Hc32LowPower::buttonActive() const {
    return bsp_low_power_button_active();
}

uint32_t Hc32LowPower::stop(uint32_t sleep_ms) {
    return mapWakeBits(bsp_low_power_stop(sleep_ms));
}

uint32_t Hc32LowPower::lastSleepMs() const {
    return bsp_low_power_last_sleep_ms();
}

bool Hc32LowPower::pollClock() const {
    return bsp_low_power_poll_clock();
}

bool Hc32LowPower::xtal32Active() const {
    return bsp_low_power_xtal32_active();
}

uint32_t Hc32LowPower::captureSramCheckAtBoot() const {
    return bsp_low_power_capture_sram_check();
}

uint32_t Hc32LowPower::sramCheckErrors() const {
    return bsp_low_power_sram_check_errors();
}

uint32_t Hc32LowPower::lastFailCause() const {
    return bsp_low_power_last_fail_cause();
}
} // namespace hal
