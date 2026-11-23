#include <assert.h>
#include <stdint.h>

#include "bsp_low_power.h"
#include "bsp_low_power_timing.h"

/** Check timer selection, compare range, and elapsed-time conversion at the supported limits. */
int main(void) {
    assert(stop_timer_ticks(1U, 1U) == 27U);
    assert(stop_timer_ms(27U, 1U) == 1U);
    assert(stop_timer_ticks(147U, 1U) <= STOP_WKTM_MAX_COUNT);
    assert(stop_timer_ticks(148U, 1U) > STOP_WKTM_MAX_COUNT);
    assert(stop_timer_ms(2048U, STOP_TMR0_DIV) == 1000U);

    const uint32_t max_ticks = stop_timer_ticks(BSP_LOW_POWER_MAX_SLEEP_MS, STOP_TMR0_DIV);
    assert(max_ticks == 52224U);
    assert(max_ticks <= UINT16_MAX);
    assert(stop_timer_ms(max_ticks, STOP_TMR0_DIV) == 25500U);
    return 0;
}
