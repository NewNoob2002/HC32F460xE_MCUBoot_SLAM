#include "bsp_status_led.h"

#define STATUS_LED_SLOW_PERIOD_MS               1000U
#define STATUS_LED_SLOW_ON_MS                   250U
#define STATUS_LED_FAST_HALF_PERIOD_MS          100U
#define STATUS_LED_HEARTBEAT_ON_MS              100U
#define STATUS_LED_CHARGING_FAST_HALF_PERIOD_MS 500U
#define STATUS_LED_CHARGING_SLOW_HALF_PERIOD_MS 1000U
#define STATUS_LED_DOUBLE_GAP_MS                200U
#define STATUS_LED_LEVEL_PERIOD_MS              3000U
#define STATUS_LED_LEVEL_STEP_MS                400U
#define STATUS_LED_LEVEL_ON_MS                  150U

#if !defined(BOOT_HOST_TEST)
#include "bsp_board_config.h"
#include "hc32_ll_gpio.h"
#endif

static enum bsp_status_led_mode g_mode;
static uint8_t g_channels;
static bool g_ready;
static bool g_override;
static uint8_t g_override_channels;
static bool g_blank;
static uint32_t g_epoch_ms;
static bool g_epoch_pending;

uint8_t bsp_status_led_sample(enum bsp_status_led_mode mode, uint32_t now_ms) {
    switch (mode) {
        case BSP_STATUS_LED_MODE_BOOT:
        case BSP_STATUS_LED_MODE_APP_FULL:
        case BSP_STATUS_LED_MODE_APP_WAKE:
            return BSP_STATUS_LED_BLUE;
        case BSP_STATUS_LED_MODE_RECOVERY:
            return now_ms % STATUS_LED_SLOW_PERIOD_MS < STATUS_LED_SLOW_ON_MS ? BSP_STATUS_LED_RED : 0U;
        case BSP_STATUS_LED_MODE_UPDATE:
            return (now_ms / STATUS_LED_FAST_HALF_PERIOD_MS) % 2U == 0U ? BSP_STATUS_LED_BLUE : 0U;
        case BSP_STATUS_LED_MODE_APP_PRIMARY:
            return now_ms % STATUS_LED_SLOW_PERIOD_MS < STATUS_LED_HEARTBEAT_ON_MS
                       ? BSP_STATUS_LED_RED | BSP_STATUS_LED_BLUE
                       : 0U;
        case BSP_STATUS_LED_MODE_APP_CHARGING_FAST:
            return (now_ms / STATUS_LED_CHARGING_FAST_HALF_PERIOD_MS) % 2U == 0U ? BSP_STATUS_LED_BLUE : 0U;
        case BSP_STATUS_LED_MODE_APP_CHARGING_SLOW:
            return (now_ms / STATUS_LED_CHARGING_SLOW_HALF_PERIOD_MS) % 2U == 0U ? BSP_STATUS_LED_BLUE : 0U;
        case BSP_STATUS_LED_MODE_APP_LOW:
            return now_ms % STATUS_LED_SLOW_PERIOD_MS < STATUS_LED_HEARTBEAT_ON_MS ? BSP_STATUS_LED_RED : 0U;
        case BSP_STATUS_LED_MODE_APP_CRITICAL:
            return (now_ms / STATUS_LED_FAST_HALF_PERIOD_MS) % 2U == 0U ? BSP_STATUS_LED_RED : 0U;
        case BSP_STATUS_LED_MODE_APP_NO_PACK: {
            /* Two 100 ms red flashes per second, distinct from the recovery slow blink. */
            const uint32_t phase = now_ms % STATUS_LED_SLOW_PERIOD_MS;
            return phase < STATUS_LED_HEARTBEAT_ON_MS
                           || (phase >= STATUS_LED_DOUBLE_GAP_MS
                               && phase < STATUS_LED_DOUBLE_GAP_MS + STATUS_LED_HEARTBEAT_ON_MS)
                       ? BSP_STATUS_LED_RED
                       : 0U;
        }
        case BSP_STATUS_LED_MODE_APP_LEVEL_1:
        case BSP_STATUS_LED_MODE_APP_LEVEL_2:
        case BSP_STATUS_LED_MODE_APP_LEVEL_3:
        case BSP_STATUS_LED_MODE_APP_LEVEL_4: {
            const uint32_t blinks = (uint32_t)(mode - BSP_STATUS_LED_MODE_APP_LEVEL_1) + 1U;
            const uint32_t phase = now_ms % STATUS_LED_LEVEL_PERIOD_MS;
            if (phase >= blinks * STATUS_LED_LEVEL_STEP_MS)
                return 0U;
            return (phase % STATUS_LED_LEVEL_STEP_MS) < STATUS_LED_LEVEL_ON_MS ? BSP_STATUS_LED_BLUE : 0U;
        }
        case BSP_STATUS_LED_MODE_ERROR:
            return BSP_STATUS_LED_RED;
        case BSP_STATUS_LED_MODE_OFF:
        case BSP_STATUS_LED_MODE_APP_IDLE:
        default:
            return 0U;
    }
}

static void apply_channels(uint8_t channels) {
    if (!g_ready || channels == g_channels)
        return;
#if !defined(BOOT_HOST_TEST)
    const uint8_t changed = channels ^ g_channels;
    if ((changed & BSP_STATUS_LED_RED) != 0U) {
        if ((channels & BSP_STATUS_LED_RED) != 0U)
            GPIO_ResetPins(BSP_STATUS_LED_PORT, BSP_STATUS_LED_RED_PIN);
        else
            GPIO_SetPins(BSP_STATUS_LED_PORT, BSP_STATUS_LED_RED_PIN);
    }
    if ((changed & BSP_STATUS_LED_BLUE) != 0U) {
        if ((channels & BSP_STATUS_LED_BLUE) != 0U)
            GPIO_ResetPins(BSP_STATUS_LED_PORT, BSP_STATUS_LED_BLUE_PIN);
        else
            GPIO_SetPins(BSP_STATUS_LED_PORT, BSP_STATUS_LED_BLUE_PIN);
    }
#endif
    g_channels = channels;
}

bool bsp_status_led_init(void) {
    if (g_ready)
        return true;
    g_ready = false;
    g_mode = BSP_STATUS_LED_MODE_OFF;
    g_channels = 0U;
    g_epoch_ms = 0U;
    g_epoch_pending = false;
#if !defined(BOOT_HOST_TEST)
    stc_gpio_init_t init;
    int32_t result;
    GPIO_SetPins(BSP_STATUS_LED_PORT, BSP_STATUS_LED_PINS);
    result = GPIO_StructInit(&init);
    init.u16PinState = PIN_STAT_SET;
    init.u16PinDir = PIN_DIR_OUT;
    init.u16PinOutputType = PIN_OUT_TYPE_CMOS;
    if (result == LL_OK)
        result = GPIO_Init(BSP_STATUS_LED_PORT, BSP_STATUS_LED_PINS, &init);
    if (result != LL_OK)
        return false;
#endif
    g_ready = true;
    return true;
}

static uint8_t current_channels(uint32_t now_ms) {
    if (g_blank)
        return 0U;
    if (g_override && g_mode != BSP_STATUS_LED_MODE_ERROR)
        return g_override_channels;
    return bsp_status_led_sample(g_mode, (uint32_t)(now_ms - g_epoch_ms));
}

void bsp_status_led_set_mode(enum bsp_status_led_mode mode) {
    if (mode > BSP_STATUS_LED_MODE_ERROR)
        mode = BSP_STATUS_LED_MODE_ERROR;
    if (g_mode == mode)
        return;
    g_mode = mode;
    g_epoch_pending = true;
    /* Sample at phase 0 immediately; the next poll anchors g_epoch_ms to its now_ms. */
    g_epoch_ms = 0U;
    apply_channels(current_channels(0U));
}

void bsp_status_led_poll(uint32_t now_ms) {
    if (g_epoch_pending) {
        g_epoch_ms = now_ms;
        g_epoch_pending = false;
    }
    apply_channels(current_channels(now_ms));
}

void bsp_status_led_restart(uint32_t now_ms) {
    g_epoch_ms = now_ms;
    g_epoch_pending = false;
    apply_channels(current_channels(now_ms));
}

uint8_t bsp_status_led_channels(void) {
    return g_channels;
}

void bsp_status_led_set_override(bool enabled, uint8_t channels) {
    g_override = enabled;
    g_override_channels = (uint8_t)(channels & (BSP_STATUS_LED_RED | BSP_STATUS_LED_BLUE));
}

void bsp_status_led_blank(bool blank, uint32_t now_ms) {
    g_blank = blank;
    bsp_status_led_poll(now_ms);
}
