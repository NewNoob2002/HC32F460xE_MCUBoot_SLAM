cmake_minimum_required(VERSION 3.28)

project(HC32F460xE_MCUBoot LANGUAGES C CXX ASM)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BOOT_BUILD_HOST_TESTS "Build host-only validation tests" OFF)
option(BSP_I2C2_V10_PINS "Test build for V1.0 boards: I2C2 on PA8 SDA / PA9 SCL, no PA8 button" OFF)
set(APP_DISCHARGE_PERIODIC_S "21600" CACHE STRING "Seconds between periodic discharge records")
set(APP_DISCHARGE_CHECKPOINT_S "1800" CACHE STRING "Seconds between discharge elapsed checkpoints")

include(cmake/MemoryMap.cmake)
include(cmake/ProductIdentity.cmake)
include(cmake/CompilerOptions.cmake)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated/Config")
configure_file(
    Config/Memory/boot_memory_map.h.in
    "${CMAKE_CURRENT_BINARY_DIR}/generated/Config/boot_memory_map.h"
    @ONLY
)
configure_file(
    Config/Product/product_identity.h.in
    "${CMAKE_CURRENT_BINARY_DIR}/generated/Config/product_identity.h"
    @ONLY
)

if(BOOT_BUILD_HOST_TESTS)
    enable_testing()
    add_subdirectory(Tests)
    return()
endif()

include(cmake/ProjectOptions.cmake)
include(cmake/FirmwareArtifacts.cmake)
include(cmake/Imgtool.cmake)

add_subdirectory(Drivers)
# Keep the vendored HC32 SDK include interface out of project warning gates.
set_property(TARGET hc32_device PROPERTY SYSTEM TRUE)
add_subdirectory(Platform)
add_subdirectory(components)
add_subdirectory(Boot)
add_subdirectory(App)
