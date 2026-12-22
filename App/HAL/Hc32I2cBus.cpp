#include "Hc32I2cBus.h"
#include "bsp_i2c.h"

namespace {
static_assert(static_cast<int>(hal::Hc32I2cBusId::Battery) == BSP_I2C_BUS_BATTERY);
static_assert(static_cast<int>(hal::Hc32I2cBusId::Charger) == BSP_I2C_BUS_CHARGER);
bsp_i2c_bus_t bus(hal::Hc32I2cBusId id) {
    return static_cast<bsp_i2c_bus_t>(id);
}
hal::Status fromBsp(int result) {
    switch (result) {
        case BSP_I2C_OK:
            return hal::Ok;
        case BSP_I2C_ERR_INIT:
            return hal::InitError;
        case BSP_I2C_ERR_ARGUMENT:
            return hal::InvalidArgument;
        case BSP_I2C_ERR_NOT_READY:
            return hal::NotReady;
        case BSP_I2C_ERR_INIT_DEINIT:
            return hal::InitDeinitError;
        case BSP_I2C_ERR_INIT_DEFAULTS:
            return hal::InitDefaultsError;
        case BSP_I2C_ERR_BUS_BUSY:
            return hal::BusBusy;
        case BSP_I2C_ERR_START_TIMEOUT:
            return hal::StartTimeout;
        case BSP_I2C_ERR_ADDR_NACK:
            return hal::AddressNack;
        case BSP_I2C_ERR_ADDR_TIMEOUT:
            return hal::AddressTimeout;
        case BSP_I2C_ERR_TX_NACK:
            return hal::TransmitNack;
        case BSP_I2C_ERR_TX_TIMEOUT:
            return hal::TransmitTimeout;
        case BSP_I2C_ERR_RESTART_TIMEOUT:
            return hal::RestartTimeout;
        case BSP_I2C_ERR_RX_ADDR_NACK:
            return hal::ReceiveAddressNack;
        case BSP_I2C_ERR_RX_ADDR_TIMEOUT:
            return hal::ReceiveAddressTimeout;
        case BSP_I2C_ERR_RX_STOP_TIMEOUT:
            return hal::ReceiveStopTimeout;
        case BSP_I2C_ERR_STOP_TIMEOUT:
            return hal::StopTimeout;
        case BSP_I2C_ERR_ARBITRATION_LOST:
            return hal::ArbitrationLost;
        case BSP_I2C_ERR_ARB_LOST_ADDR:
            return hal::ArbitrationLostAddress;
        case BSP_I2C_ERR_ARB_LOST_TX:
            return hal::ArbitrationLostTransmit;
        case BSP_I2C_ERR_ARB_LOST_RESTART:
            return hal::ArbitrationLostRestart;
        case BSP_I2C_ERR_ARB_LOST_RX:
            return hal::ArbitrationLostReceive;
        default:
            return hal::UnknownError;
    }
}
} // namespace
namespace hal {
Status Hc32I2cBus::init() {
    return fromBsp(bsp_i2c_init(bus(id_)));
}
uint32_t Hc32I2cBus::recoveries() {
    return bsp_i2c_recovery_count(bus(id_));
}
int Hc32I2cBus::lastRecoveryError() {
    return bsp_i2c_last_recovery_error(bus(id_));
}
uint32_t Hc32I2cBus::faultTrigger() {
    return bsp_i2c_fault_trigger(bus(id_));
}
Status Hc32I2cBus::probe(uint8_t address) {
    return fromBsp(bsp_i2c_probe(bus(id_), address));
}
Status Hc32I2cBus::write(uint8_t address, const uint8_t* data, uint32_t length) {
    return fromBsp(bsp_i2c_write(bus(id_), address, data, length));
}
Status Hc32I2cBus::readReg(uint8_t address, uint8_t reg, uint8_t* data, uint32_t length) {
    return fromBsp(bsp_i2c_read_reg(bus(id_), address, reg, data, length));
}
} // namespace hal
