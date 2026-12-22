#ifndef BSP_I2C_H
#define BSP_I2C_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* Board I2C buses; units and pins come from bsp_board_config.h. */
typedef enum bsp_i2c_bus {
    BSP_I2C_BUS_BATTERY = 0, /* BQ40Z50 packs and HUSB238 */
    BSP_I2C_BUS_CHARGER = 1, /* MP2762A */
    BSP_I2C_BUS_COUNT = 2,
} bsp_i2c_bus_t;

enum bsp_i2c_result {
    BSP_I2C_OK = 0,
    BSP_I2C_ERR_INIT = -1,
    BSP_I2C_ERR_ARGUMENT = -2,
    BSP_I2C_ERR_NOT_READY = -3,
    BSP_I2C_ERR_INIT_DEINIT = -4,
    BSP_I2C_ERR_INIT_DEFAULTS = -5,
    BSP_I2C_ERR_BUS_BUSY = -6,
    BSP_I2C_ERR_START_TIMEOUT = -7,
    BSP_I2C_ERR_ADDR_NACK = -8,
    BSP_I2C_ERR_ADDR_TIMEOUT = -9,
    BSP_I2C_ERR_TX_NACK = -10,
    BSP_I2C_ERR_TX_TIMEOUT = -11,
    BSP_I2C_ERR_RESTART_TIMEOUT = -12,
    BSP_I2C_ERR_RX_ADDR_NACK = -13,
    BSP_I2C_ERR_RX_ADDR_TIMEOUT = -14,
    BSP_I2C_ERR_RX_STOP_TIMEOUT = -15,
    BSP_I2C_ERR_STOP_TIMEOUT = -18,
    BSP_I2C_ERR_ARBITRATION_LOST = -19, /* probe address phase */
    /* Arbitration lost by stage: on a single-master bus this means SDA read 0 while released, i.e. a glitch or a
     * slave that fell out of bit sync. The stage tells an SCL glitch (slave ahead) from SDA noise. */
    BSP_I2C_ERR_ARB_LOST_ADDR = -20,
    BSP_I2C_ERR_ARB_LOST_TX = -21,
    BSP_I2C_ERR_ARB_LOST_RESTART = -22,
    BSP_I2C_ERR_ARB_LOST_RX = -23,
};

/* Every function takes the bus; an out-of-range bus returns BSP_I2C_ERR_ARGUMENT (or 0 for the diagnostics).
 * Requires write protection to be unlocked by the caller, and the timebase for bus recovery. Clears a bus held by a
 * slave first. After a configuration failure or a transfer that cannot START, subsequent transfers can retry the
 * bus clear and peripheral configuration at most once per second. Arbitration loss and mid-transfer timeouts clear
 * the bus at once, before the failing call returns, and count as a recovery. */
int bsp_i2c_init(bsp_i2c_bus_t bus);
/** Runtime bus recoveries since boot, for diagnostics. */
uint32_t bsp_i2c_recovery_count(bsp_i2c_bus_t bus);
/** Result of the latest bus clear and peripheral configuration attempt, or BSP_I2C_OK before the first attempt. */
int bsp_i2c_last_recovery_error(bsp_i2c_bus_t bus);
/** START failure that last faulted the bus: bits 31..24 address, 23..16 error (int8); bits 15..8/7..0 address and
 *  error of the failed transfer before it. A zero half means none. */
uint32_t bsp_i2c_fault_trigger(bsp_i2c_bus_t bus);
int bsp_i2c_probe(bsp_i2c_bus_t bus, uint8_t address);
int bsp_i2c_write(bsp_i2c_bus_t bus, uint8_t address, const uint8_t* data, uint32_t length);
int bsp_i2c_read_reg(bsp_i2c_bus_t bus, uint8_t address, uint8_t reg, uint8_t* data, uint32_t length);

#ifdef __cplusplus
}
#endif

#endif
