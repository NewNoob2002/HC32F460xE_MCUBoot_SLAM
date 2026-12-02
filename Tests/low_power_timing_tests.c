#include <assert.h>
#include <stdint.h>

#include "bsp_low_power.h"
#include "bsp_low_power_timing.h"

/** Check timer selection, compare range, and elapsed-time conversion at the supported limits. */
int main(void) {
    assert(stop_timer_ticks(1U, 1U) == 32U);
    assert(stop_timer_ms(32U, 1U) == 1U);
    assert(stop_timer_ticks(124U, 1U) == 4063U);
    assert(stop_timer_ticks(124U, 1U) <= STOP_WKTM_MAX_COUNT);
    assert(stop_timer_ticks(125U, 1U) > STOP_WKTM_MAX_COUNT);
    assert(stop_timer_ms(4063U, 1U) == 124U);

    assert(stop_timer_ticks(40000U, STOP_TMR0_DIV) == 20480U);
    assert(stop_timer_ms(20480U, STOP_TMR0_DIV) == 40000U);
    assert(stop_timer_ms(1U, STOP_TMR0_DIV) == 2U);
    assert(stop_timer_ms(32U, STOP_TMR0_DIV) == 63U);

    assert(BSP_LOW_POWER_MAX_SLEEP_MS == 47600U);
    const uint32_t max_ticks = stop_timer_ticks(BSP_LOW_POWER_MAX_SLEEP_MS, STOP_TMR0_DIV);
    assert(max_ticks == 24371U);
    assert(max_ticks <= UINT16_MAX);
    assert(stop_timer_ms(max_ticks, STOP_TMR0_DIV) == 47600U);

    const uint32_t xtal32_max_ticks = stop_timer_ticks(XTAL32_MAX_SLEEP_MS, STOP_TMR0_DIV);
    assert(xtal32_max_ticks == 28364U);
    assert(stop_timer_ms(xtal32_max_ticks, STOP_TMR0_DIV) == 55398U);
    assert(stop_timer_ms(32768U, 1U) == 1000U);

    /* 8 MHz / 32768 Hz * 128 periods = 31250 counts. The inverse ratio bounds are 30941..31565. */
    assert(stop_xtal32_frequency_valid(31250U, 8000000U));
    assert(stop_xtal32_frequency_valid(30941U, 8000000U));
    assert(!stop_xtal32_frequency_valid(30940U, 8000000U));
    assert(stop_xtal32_frequency_valid(31565U, 8000000U));
    assert(!stop_xtal32_frequency_valid(31566U, 8000000U));
    assert(!stop_xtal32_frequency_valid(0U, 8000000U));
    return 0;
}
