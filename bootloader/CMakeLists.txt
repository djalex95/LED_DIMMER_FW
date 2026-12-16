cmake_minimum_required(VERSION 3.21)
project(DimmerBoot C ASM)
# LED dimmer bootloader (DimmerBoot.elf/.hex). Built on its own (review/verify.ps1, with
# arm-toolchain.cmake) or as part of the application tree (DIMMER_WITH_BOOTLOADER).
include("${CMAKE_CURRENT_LIST_DIR}/../version.cmake")
set(CMAKE_C_STANDARD 11)
set(STM32_PACK_ROOT "$ENV{LOCALAPPDATA}/stm32cube/packs/STMicroelectronics" CACHE PATH "Installed ST packs")
set(FW_DIR "${CMAKE_CURRENT_LIST_DIR}/..")
set(GEN_DIR "${FW_DIR}")
set(BOOT_DEVICE_DIR "${GEN_DIR}/user_modifiable/Device/STM32C552RET6")
set(HAL_DIR "${STM32_PACK_ROOT}/stm32c5xx_hal_drivers/2.1.0/hal")
set(N2K_DIR "${FW_DIR}/../NMEA2000-STM32")

add_executable(DimmerBoot
 "${FW_DIR}/app/src/pin_crypto.c" "${FW_DIR}/vendor/tiny-aes/aes.c"
 src/boot_image.c src/boot_main.c src/boot_proto.c src/boot_flash.c src/boot_ble.c
 # Proteus frame codec and serial number shared with the application (BLE update).
 "${FW_DIR}/app/src/proteus.c" "${FW_DIR}/app/src/device_id.c"
 "${BOOT_DEVICE_DIR}/startup_stm32c552xx.c" "${BOOT_DEVICE_DIR}/system_stm32c5xx.c"
 # Same clock and CAN configuration as the application (Cube-generated).
 "${GEN_DIR}/generated/hal/mx_rcc.c" "${GEN_DIR}/generated/hal/mx_fdcan1.c"
 "${HAL_DIR}/stm32c5xx_hal.c" "${HAL_DIR}/stm32c5xx_hal_cortex.c" "${HAL_DIR}/stm32c5xx_hal_rcc.c"
 "${HAL_DIR}/stm32c5xx_hal_gpio.c" "${HAL_DIR}/stm32c5xx_hal_fdcan.c"
 "${HAL_DIR}/stm32c5xx_hal_flash.c" "${HAL_DIR}/stm32c5xx_hal_flash_itf.c"
 "${N2K_DIR}/src/n2k.c" "${N2K_DIR}/ports/stm32/n2k_stm32_hal2.c")
set_target_properties(DimmerBoot PROPERTIES SUFFIX ".elf")
# hal_conf/ first: its stm32c5xx_hal_conf.h wraps the generated one and enables flash writes.
target_include_directories(DimmerBoot PRIVATE hal_conf include
 "${GEN_DIR}/generated/hal" "${GEN_DIR}/user_modifiable/_debug_GCC_STM32C552RET6"
 "${FW_DIR}/app/include" "${N2K_DIR}/include" "${N2K_DIR}/ports/stm32"
 "${STM32_PACK_ROOT}/CMSIS/6.3.0/CMSIS/Core/Include" "${STM32_PACK_ROOT}/stm32c5xx_dfp/2.1.0/Include"
 "${HAL_DIR}" "${STM32_PACK_ROOT}/stm32c5xx_hal_drivers/2.1.0/ll")
target_compile_definitions(DimmerBoot PRIVATE STM32C552xx _RTE_ USE_EXTERNAL_ENV $<$<BOOL:${DIMMER_RELEASE}>:DIMMER_RELEASE>)
# Start lines on the debug UART (J11), never in a release (see docs/DEBUG_UART.md).
option(DIMMER_DEBUG_UART "Debug UART start lines" ON)
if(DIMMER_DEBUG_UART AND DIMMER_DEBUG_BUILD)
 target_compile_definitions(DimmerBoot PRIVATE DIMMER_DEBUG_UART=1)
endif()
target_compile_options(DimmerBoot PRIVATE -mcpu=cortex-m33 -mfpu=fpv5-sp-d16 -mfloat-abi=hard -mthumb -Os -g3
 -Wall -Wextra -ffunction-sections -fdata-sections -fstack-usage
 -include "${STM32_PACK_ROOT}/stm32c5xx_dfp/2.1.0/RTE_Components.h")
target_link_options(DimmerBoot PRIVATE -mcpu=cortex-m33 -mfpu=fpv5-sp-d16 -mfloat-abi=hard -mthumb --specs=nano.specs -nostartfiles
 -Wl,--undefined=dimmer_bootloader_version -Wl,--undefined=dimmer_boot_info "-T${CMAKE_CURRENT_LIST_DIR}/bootloader.ld"
 -Wl,--gc-sections "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/DimmerBoot.map")
set_property(TARGET DimmerBoot APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/bootloader.ld")
# Intel HEX keeps the gap before the boot info block empty (for STM32CubeProgrammer).
add_custom_command(TARGET DimmerBoot POST_BUILD
 COMMAND ${CMAKE_OBJCOPY} -O ihex DimmerBoot.elf DimmerBoot.hex)
