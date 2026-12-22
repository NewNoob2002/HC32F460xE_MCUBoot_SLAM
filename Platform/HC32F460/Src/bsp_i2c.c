#include "bsp_i2c.h"

#include <stdbool.h>
#include <stddef.h>

#include "bsp_board_config.h"
#include "bsp_timebase.h"
#include "hc32_ll.h"

/* LL wait loops count iterations, so a fixed count lasts 4x longer at 50 MHz than at 200 MHz. Scale it with
 * SYSCLK so every wait lasts at least ~30 ms (one iteration takes >= 4 cycles): above the 25 ms SMBus per-message
 * clock-stretch limit (tLOW:SEXT) that the BQ40Z50 may use. */
#define BSP_I2C_WAIT_MS              30UL
#define BSP_I2C_WAIT_LOOP_CYCLES     4UL
#define BSP_I2C_TIMEOUT              (SystemCoreClock / 1000UL * BSP_I2C_WAIT_MS / BSP_I2C_WAIT_LOOP_CYCLES)
/* A stuck bus is cleared and the peripheral re-initialised at most this often; in between transfers fail at once so
 * a dead bus cannot stall the cooperative loop for seconds. */
#define BSP_I2C_RECOVERY_INTERVAL_MS 1000UL

struct bus_config {
    CM_I2C_TypeDef* unit;
    uint32_t clock;
    uint32_t baudrate;
    uint8_t scl_port;
    uint16_t scl_pin;
    uint16_t scl_function;
    uint8_t sda_port;
    uint16_t sda_pin;
    uint16_t sda_function;
};

struct bus_state {
    bool init_attempted;
    bool ready;
    bool fault;
    uint32_t last_recovery_ms;
    uint32_t recoveries;
    int last_recovery_error;
    /* Diagnostics: the latest failed transfer (address << 8 | int8 error), and a snapshot of the START failure that
     * last faulted the bus together with the failure before it. */
    uint16_t last_failure;
    uint32_t fault_trigger;
};

struct bus {
    const struct bus_config* config;
    struct bus_state* state;
};

static const struct bus_config g_configs[BSP_I2C_BUS_COUNT] = {
    [BSP_I2C_BUS_BATTERY] = {BSP_I2C2, BSP_I2C2_CLOCK, BSP_I2C2_BAUDRATE, BSP_I2C2_SCL_PORT, BSP_I2C2_SCL_PIN,
                             BSP_I2C2_SCL_FUNCTION, BSP_I2C2_SDA_PORT, BSP_I2C2_SDA_PIN, BSP_I2C2_SDA_FUNCTION},
    [BSP_I2C_BUS_CHARGER] = {BSP_I2C3, BSP_I2C3_CLOCK, BSP_I2C3_BAUDRATE, BSP_I2C3_SCL_PORT, BSP_I2C3_SCL_PIN,
                             BSP_I2C3_SCL_FUNCTION, BSP_I2C3_SDA_PORT, BSP_I2C3_SDA_PIN, BSP_I2C3_SDA_FUNCTION},
};
static struct bus_state g_states[BSP_I2C_BUS_COUNT];

static bool lookup(bsp_i2c_bus_t id, struct bus* bus) {
    if ((unsigned)id >= (unsigned)BSP_I2C_BUS_COUNT)
        return false;
    bus->config = &g_configs[id];
    bus->state = &g_states[id];
    return true;
}

static bool status_is_set(const struct bus* bus, uint32_t flag) {
    return I2C_GetStatus(bus->config->unit, flag) == SET;
}

/* I2C-bus specification UM10204 rev. 7, 3.1.16 "Bus clear": an MCU reset in the middle of a read leaves the slave
 * driving a 0 on SDA, and no START is possible afterwards (HIL 2026-11-04: SDA held low after a J-Link reset, every
 * device returned START timeout). Clock SCL as open-drain GPIO up to nine times until SDA is released, then send a
 * STOP. Half periods of 5 us keep the 100 kHz bus timing. */
static bool bus_clear(const struct bus_config* c) {
    stc_gpio_init_t gpio;
    bool released;

    GPIO_SetFunc(c->scl_port, c->scl_pin, GPIO_FUNC_0);
    GPIO_SetFunc(c->sda_port, c->sda_pin, GPIO_FUNC_0);
    (void)GPIO_StructInit(&gpio);
    gpio.u16PinState = PIN_STAT_SET;
    gpio.u16PinDir = PIN_DIR_OUT;
    gpio.u16PinOutputType = PIN_OUT_TYPE_NMOS;
    (void)GPIO_Init(c->scl_port, c->scl_pin, &gpio);
    (void)GPIO_Init(c->sda_port, c->sda_pin, &gpio);
    DDL_DelayUS(5UL);
    for (unsigned i = 0U; i < 9U && GPIO_ReadInputPins(c->sda_port, c->sda_pin) == PIN_RESET; ++i) {
        GPIO_ResetPins(c->scl_port, c->scl_pin);
        DDL_DelayUS(5UL);
        GPIO_SetPins(c->scl_port, c->scl_pin);
        DDL_DelayUS(5UL);
    }
    released = GPIO_ReadInputPins(c->sda_port, c->sda_pin) == PIN_SET;
    /* STOP: SDA rises while SCL is high. */
    GPIO_ResetPins(c->scl_port, c->scl_pin);
    DDL_DelayUS(5UL);
    GPIO_ResetPins(c->sda_port, c->sda_pin);
    DDL_DelayUS(5UL);
    GPIO_SetPins(c->scl_port, c->scl_pin);
    DDL_DelayUS(5UL);
    GPIO_SetPins(c->sda_port, c->sda_pin);
    DDL_DelayUS(5UL);
    /* Back to the reset (input) configuration the I2C function was validated with. */
    (void)GPIO_StructInit(&gpio);
    (void)GPIO_Init(c->scl_port, c->scl_pin, &gpio);
    (void)GPIO_Init(c->sda_port, c->sda_pin, &gpio);
    return released;
}

static void finish_transfer(const struct bus* bus) {
    I2C_AckConfig(bus->config->unit, I2C_ACK);
    I2C_ClearStatus(bus->config->unit, I2C_FLAG_CLR_ALL);
    I2C_Cmd(bus->config->unit, DISABLE);
}

static uint16_t pack_failure(uint8_t address, int error) {
    return (uint16_t)(((uint16_t)address << 8) | (uint8_t)(int8_t)error);
}

static int note_failure(const struct bus* bus, uint8_t address, int error) {
    bus->state->last_failure = pack_failure(address, error);
    return error;
}

static void abort_transfer(const struct bus* bus) {
    (void)I2C_Stop(bus->config->unit, BSP_I2C_TIMEOUT);
    finish_transfer(bus);
}

static int recover(const struct bus* bus);

static bool is_arbitration_lost(int error) {
    return error == BSP_I2C_ERR_ARBITRATION_LOST
           || (error <= BSP_I2C_ERR_ARB_LOST_ADDR && error >= BSP_I2C_ERR_ARB_LOST_RX);
}

/* Ends a transfer that failed after START. A NACK leaves the master owning a sane bus, so a STOP suffices. After
 * arbitration loss the peripheral is no longer master and cannot send STOP (the wait only burns the 30 ms timeout),
 * and after a mid-transfer timeout a slave may be parked inside a byte holding SDA. Both clear the bus at once so
 * only this transfer fails, instead of the next START reporting BUS_BUSY and every transfer failing until the
 * rate-limited recovery (HIL 2026-12-07: 0x0B arbitration loss followed by 0x0C/0x5C BUS_BUSY). */
static int fail_transfer(const struct bus* bus, uint8_t address, int error) {
    const bool desync = is_arbitration_lost(error) || error == BSP_I2C_ERR_ADDR_TIMEOUT
                        || error == BSP_I2C_ERR_TX_TIMEOUT || error == BSP_I2C_ERR_RESTART_TIMEOUT
                        || error == BSP_I2C_ERR_RX_ADDR_TIMEOUT || error == BSP_I2C_ERR_RX_STOP_TIMEOUT
                        || error == BSP_I2C_ERR_STOP_TIMEOUT;

    if (desync) {
        finish_transfer(bus);
        bus->state->last_recovery_ms = bsp_millis();
        (void)recover(bus);
    } else {
        abort_transfer(bus);
    }
    return note_failure(bus, address, error);
}

static int address_error(const struct bus* bus, int32_t result, bool receive) {
    if (status_is_set(bus, I2C_FLAG_ARBITRATE_FAIL))
        return BSP_I2C_ERR_ARB_LOST_ADDR;
    if (result == LL_ERR || status_is_set(bus, I2C_FLAG_NACKF))
        return receive ? BSP_I2C_ERR_RX_ADDR_NACK : BSP_I2C_ERR_ADDR_NACK;
    return receive ? BSP_I2C_ERR_RX_ADDR_TIMEOUT : BSP_I2C_ERR_ADDR_TIMEOUT;
}

static int data_error(const struct bus* bus) {
    if (status_is_set(bus, I2C_FLAG_ARBITRATE_FAIL))
        return BSP_I2C_ERR_ARB_LOST_TX;
    return status_is_set(bus, I2C_FLAG_NACKF) ? BSP_I2C_ERR_TX_NACK : BSP_I2C_ERR_TX_TIMEOUT;
}

static int check_bus(const struct bus* bus);

static int start_transfer(const struct bus* bus, uint8_t address, uint8_t direction) {
    CM_I2C_TypeDef* const unit = bus->config->unit;
    bool bus_was_busy;
    int32_t result;
    const int health = check_bus(bus);

    if (health != BSP_I2C_OK)
        return health;
    if (!bus->state->ready)
        return BSP_I2C_ERR_NOT_READY;
    I2C_Cmd(unit, ENABLE);
    I2C_SWResetCmd(unit, ENABLE);
    I2C_SWResetCmd(unit, DISABLE);
    bus_was_busy = status_is_set(bus, I2C_FLAG_BUSY);
    result = I2C_Start(unit, BSP_I2C_TIMEOUT);
    if (result != LL_OK) {
        int error = bus_was_busy ? BSP_I2C_ERR_BUS_BUSY : BSP_I2C_ERR_START_TIMEOUT;

        abort_transfer(bus);
        /* No START means the bus is held (typically SDA by a slave): recover on the next transfer. The failure
         * before this one usually names the device that left the bus held. */
        bus->state->fault_trigger = ((uint32_t)pack_failure(address, error) << 16) | bus->state->last_failure;
        bus->state->fault = true;
        return note_failure(bus, address, error);
    }
    result = I2C_TransAddr(unit, address, direction, BSP_I2C_TIMEOUT);
    if (result != LL_OK)
        return fail_transfer(bus, address, address_error(bus, result, direction == I2C_DIR_RX));
    return BSP_I2C_OK;
}

static int configure(const struct bus* bus) {
    const struct bus_config* const c = bus->config;
    struct bus_state* const s = bus->state;
    stc_i2c_init_t init;
    float32_t error;
    int32_t result;

    s->ready = false;
    /* HIL 2026-11-23: a configure failure after bus clear latched NotReady until reboot. */
    s->fault = true;
    const bool bus_cleared = bus_clear(c);
    GPIO_SetFunc(c->scl_port, c->scl_pin, c->scl_function);
    GPIO_SetFunc(c->sda_port, c->sda_pin, c->sda_function);
    FCG_Fcg1PeriphClockCmd(c->clock, ENABLE);
    result = I2C_DeInit(c->unit);
    if (result != LL_OK) {
        s->last_recovery_error = BSP_I2C_ERR_INIT_DEINIT;
        return s->last_recovery_error;
    }
    result = I2C_StructInit(&init);
    if (result != LL_OK) {
        s->last_recovery_error = BSP_I2C_ERR_INIT_DEFAULTS;
        return s->last_recovery_error;
    }
    init.u32ClockDiv = I2C_CLK_DIV8;
    init.u32Baudrate = c->baudrate;
    init.u32SclTime = 3UL;
    result = I2C_Init(c->unit, &init, &error);
    if (result != LL_OK) {
        s->last_recovery_error = BSP_I2C_ERR_INIT;
        return s->last_recovery_error;
    }
    I2C_BusWaitCmd(c->unit, ENABLE);
    /* Reset FLTR (0x10) filters only one I2C clock digitally and leaves the analog filter off; charger switching
     * spikes on SCL/SDA then desynchronise the BQ40Z50 (HIL 2026-12-07: arbitration loss rising with charge current).
     * Four I2C clocks (PCLK3/8) stay far below the 100 kHz bit time. */
    I2C_DigitalFilterConfig(c->unit, I2C_DIG_FILTER_CLK_DIV4);
    I2C_DigitalFilterCmd(c->unit, ENABLE);
    I2C_AnalogFilterCmd(c->unit, ENABLE);
    s->fault = !bus_cleared;
    s->ready = true;
    s->last_recovery_error = bus_cleared ? BSP_I2C_OK : BSP_I2C_ERR_BUS_BUSY;
    return BSP_I2C_OK;
}

int bsp_i2c_init(bsp_i2c_bus_t id) {
    struct bus bus;

    if (!lookup(id, &bus))
        return BSP_I2C_ERR_ARGUMENT;
    bus.state->init_attempted = true;
    bus.state->last_recovery_ms = bsp_millis();
    return configure(&bus);
}

uint32_t bsp_i2c_recovery_count(bsp_i2c_bus_t id) {
    struct bus bus;
    return lookup(id, &bus) ? bus.state->recoveries : 0U;
}

int bsp_i2c_last_recovery_error(bsp_i2c_bus_t id) {
    struct bus bus;
    return lookup(id, &bus) ? bus.state->last_recovery_error : 0;
}

uint32_t bsp_i2c_fault_trigger(bsp_i2c_bus_t id) {
    struct bus bus;
    return lookup(id, &bus) ? bus.state->fault_trigger : 0U;
}

/* Called before every transfer: a bus marked faulted is cleared and re-initialised once the interval has passed. */
static int check_bus(const struct bus* bus) {
    if (!bus->state->fault)
        return BSP_I2C_OK;
    if ((uint32_t)(bsp_millis() - bus->state->last_recovery_ms) < BSP_I2C_RECOVERY_INTERVAL_MS)
        return BSP_I2C_ERR_BUS_BUSY;
    bus->state->last_recovery_ms = bsp_millis();
    return recover(bus);
}

/* Clears the bus and re-initialises the peripheral now; the caller owns the rate limit. */
static int recover(const struct bus* bus) {
    ++bus->state->recoveries;
    /* The App re-locks GPIO (PWPR) before its loop, which would silently drop the pin reconfiguration. Unlock only
     * for the recovery and restore the caller's state, so an init-time recovery does not lock GPIO early. FCG1
     * (the I2C clock gates) is not write-protected. */
    const bool gpio_locked = READ_REG16_BIT(CM_GPIO->PWPR, GPIO_PWPR_WE) == 0U;
    if (gpio_locked)
        GPIO_REG_Unlock();
    const int result = configure(bus);
    if (gpio_locked)
        GPIO_REG_Lock();
    if (result != BSP_I2C_OK)
        return result;
    return bus->state->fault ? BSP_I2C_ERR_BUS_BUSY : BSP_I2C_OK;
}

/* Common entry checks; the bus must have been initialised once so recovery has a configuration to restore. */
static int begin(bsp_i2c_bus_t id, struct bus* bus, uint8_t address, bool needs_data, const uint8_t* data,
                 uint32_t length) {
    if (!lookup(id, bus))
        return BSP_I2C_ERR_ARGUMENT;
    if (!bus->state->init_attempted)
        return BSP_I2C_ERR_NOT_READY;
    if (address > 0x7FU || (needs_data && (data == NULL || length == 0U)))
        return BSP_I2C_ERR_ARGUMENT;
    return BSP_I2C_OK;
}

int bsp_i2c_probe(bsp_i2c_bus_t id, uint8_t address) {
    struct bus bus;
    int result = begin(id, &bus, address, false, NULL, 0U);

    if (result != BSP_I2C_OK)
        return result;
    result = start_transfer(&bus, address, I2C_DIR_TX);
    if (result != BSP_I2C_OK)
        return result;
    if (I2C_Stop(bus.config->unit, BSP_I2C_TIMEOUT) != LL_OK)
        return fail_transfer(&bus, address, BSP_I2C_ERR_STOP_TIMEOUT);
    finish_transfer(&bus);
    return BSP_I2C_OK;
}

int bsp_i2c_write(bsp_i2c_bus_t id, uint8_t address, const uint8_t* data, uint32_t length) {
    struct bus bus;
    int result = begin(id, &bus, address, true, data, length);

    if (result != BSP_I2C_OK)
        return result;
    result = start_transfer(&bus, address, I2C_DIR_TX);
    if (result != BSP_I2C_OK)
        return result;
    result = I2C_TransData(bus.config->unit, data, length, BSP_I2C_TIMEOUT);
    if (result != LL_OK || status_is_set(&bus, I2C_FLAG_NACKF))
        return fail_transfer(&bus, address, data_error(&bus));
    if (I2C_Stop(bus.config->unit, BSP_I2C_TIMEOUT) != LL_OK)
        return fail_transfer(&bus, address, BSP_I2C_ERR_STOP_TIMEOUT);
    finish_transfer(&bus);
    return BSP_I2C_OK;
}

int bsp_i2c_read_reg(bsp_i2c_bus_t id, uint8_t address, uint8_t reg, uint8_t* data, uint32_t length) {
    struct bus bus;
    int result = begin(id, &bus, address, true, data, length);

    if (result != BSP_I2C_OK)
        return result;
    CM_I2C_TypeDef* const unit = bus.config->unit;
    result = start_transfer(&bus, address, I2C_DIR_TX);
    if (result != BSP_I2C_OK)
        return result;
    result = I2C_TransData(unit, &reg, 1U, BSP_I2C_TIMEOUT);
    if (result != LL_OK || status_is_set(&bus, I2C_FLAG_NACKF))
        return fail_transfer(&bus, address, data_error(&bus));
    if (I2C_Restart(unit, BSP_I2C_TIMEOUT) != LL_OK)
        return fail_transfer(&bus, address,
                             status_is_set(&bus, I2C_FLAG_ARBITRATE_FAIL) ? BSP_I2C_ERR_ARB_LOST_RESTART
                                                                          : BSP_I2C_ERR_RESTART_TIMEOUT);
    if (length == 1U)
        I2C_AckConfig(unit, I2C_NACK);
    result = I2C_TransAddr(unit, address, I2C_DIR_RX, BSP_I2C_TIMEOUT);
    if (result != LL_OK)
        return fail_transfer(&bus, address, address_error(&bus, result, true));
    result = I2C_MasterReceiveDataAndStop(unit, data, length, BSP_I2C_TIMEOUT);
    I2C_AckConfig(unit, I2C_ACK);
    if (result != LL_OK)
        return fail_transfer(&bus, address,
                             status_is_set(&bus, I2C_FLAG_ARBITRATE_FAIL) ? BSP_I2C_ERR_ARB_LOST_RX
                                                                          : BSP_I2C_ERR_RX_STOP_TIMEOUT);
    finish_transfer(&bus);
    return BSP_I2C_OK;
}
