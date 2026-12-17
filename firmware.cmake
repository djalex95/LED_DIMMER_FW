# Application-owned build integration. Include once at the END of the root CMakeLists.txt (CubeMX2 export).
#
# Rev 0.6.1 development images only. The BTS bootloader and console are incompatible.
option(DIMMER_REV061_PROBE "Rev 0.6.1 SWD only, all outputs inhibited" OFF)
option(DIMMER_REV061_APP "Standalone Rev 0.6.1 development firmware" OFF)
if(DIMMER_REV061_PROBE AND DIMMER_REV061_APP)
 message(FATAL_ERROR "Select one Rev 0.6.1 target")
elseif(NOT DIMMER_REV061_APP AND NOT DIMMER_REV061_PROBE)
 message(FATAL_ERROR "Use rev061_app or rev061_probe. Build BTS firmware on nmea-dev.")
endif()
if(DIMMER_REV061_PROBE AND (DIMMER_BOOT_LAYOUT OR DIMMER_WITH_BOOTLOADER OR DIMMER_RELEASE))
 message(FATAL_ERROR "Probe requires standalone debug layout")
endif()
if((DIMMER_BOOT_LAYOUT AND NOT DIMMER_WITH_BOOTLOADER) OR (DIMMER_WITH_BOOTLOADER AND NOT DIMMER_BOOT_LAYOUT) OR (DIMMER_RELEASE AND NOT DIMMER_BOOT_LAYOUT))
 message(FATAL_ERROR "Use rev061_factory for bootloader builds")
endif()
target_sources(LED_Dimmer PRIVATE app/src/rev061_io.c app/src/ina301_guard.c)
target_include_directories(LED_Dimmer PRIVATE app/include)
# Reject a regenerated Cube clock file that silently drops the board override.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS generated/hal/mx_rcc.c)
file(READ generated/hal/mx_rcc.c probe_rcc)
if(NOT probe_rcc MATCHES "config_psi.psi_ref = HAL_RCC_PSI_REF_16MHZ")
 message(FATAL_ERROR "Restore the Rev 0.6.1 PSI reference before building")
endif()
if(DIMMER_REV061_PROBE)
 set_source_files_properties(main.c PROPERTIES HEADER_FILE_ONLY TRUE)
 set_target_properties(LED_Dimmer PROPERTIES OUTPUT_NAME "Rev061_Probe")
 target_compile_definitions(LED_Dimmer PRIVATE DIMMER_REV061_PROBE=1)
 target_sources(LED_Dimmer PRIVATE app/src/rev061_probe.c)
 return()
endif()
include("${CMAKE_CURRENT_LIST_DIR}/version.cmake")
# The BTS debug console writes incompatible pins. Do not link it on Rev 0.6.1.
if(DIMMER_RELEASE)
 target_compile_definitions(LED_Dimmer PRIVATE DIMMER_RELEASE)
endif()
if(NOT DIMMER_BOOT_LAYOUT)
 set_target_properties(LED_Dimmer PROPERTIES OUTPUT_NAME "Rev061_App")
endif()
target_compile_definitions(LED_Dimmer PRIVATE DIMMER_REV061_APP=1 DIMMER_BRINGUP_LOCK=1)
set(DIMMER_APP_DIR "${CMAKE_CURRENT_LIST_DIR}/app")
target_sources(LED_Dimmer PRIVATE "${DIMMER_APP_DIR}/src/dimmer.c" "${DIMMER_APP_DIR}/src/current_average.c" "${DIMMER_APP_DIR}/src/dimmer_runtime.c"
 "${DIMMER_APP_DIR}/src/output_rev061.c"
 "${DIMMER_APP_DIR}/src/adc_trace.c"
 "${DIMMER_APP_DIR}/src/output_config.c"
 "${DIMMER_APP_DIR}/src/pwm_curve.c")
target_include_directories(LED_Dimmer PRIVATE "${DIMMER_APP_DIR}/include" "${CMAKE_CURRENT_LIST_DIR}/bootloader/include")
# Own RTOS startup; do not compile unused Cube placeholder tasks / duplicate hook.
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/generated/middleware/mx_freertos_app.c" PROPERTIES HEADER_FILE_ONLY TRUE)

set(DIMMER_N2K_DIR "${CMAKE_CURRENT_LIST_DIR}/../NMEA2000-STM32")
target_sources(LED_Dimmer PRIVATE
 "${DIMMER_APP_DIR}/src/settings_store.c"
 "${DIMMER_APP_DIR}/src/dimmer_storage.c"
 "${DIMMER_APP_DIR}/src/storage_service.c"
 "${DIMMER_N2K_DIR}/src/n2k.c"
 "${DIMMER_N2K_DIR}/src/n2k_persistence.c"
 "${DIMMER_N2K_DIR}/src/n2k_m24c04.c")
target_include_directories(LED_Dimmer PRIVATE "${DIMMER_N2K_DIR}/include")

target_sources(LED_Dimmer PRIVATE
 "${DIMMER_APP_DIR}/src/can_bridge.c"
 "${DIMMER_APP_DIR}/src/can_runtime.c"
 "${DIMMER_APP_DIR}/src/device_id.c"
 "${DIMMER_APP_DIR}/src/proteus.c"
 "${DIMMER_APP_DIR}/src/ble_proto.c"
 "${DIMMER_APP_DIR}/src/ble_runtime.c"
 "${DIMMER_APP_DIR}/src/pin_crypto.c" "${DIMMER_APP_DIR}/../vendor/tiny-aes/aes.c"
 "${DIMMER_APP_DIR}/src/ble_security.c"
 "${DIMMER_APP_DIR}/src/factory_reset.c"
 "${DIMMER_N2K_DIR}/ports/stm32/n2k_stm32_hal2.c")
target_include_directories(LED_Dimmer PRIVATE "${DIMMER_N2K_DIR}/ports/stm32")

option(DIMMER_BOOT_LAYOUT "Link application behind the reviewed bootloader layout" OFF)
if(DIMMER_BOOT_LAYOUT)
 target_link_options(LED_Dimmer PRIVATE "-Wl,--defsym=DIMMER_APP_IMAGE=1")
endif()

# The user linker file is also an input: changing it must trigger a relink.
set_property(TARGET LED_Dimmer APPEND PROPERTY LINK_DEPENDS
 "${CMAKE_CURRENT_SOURCE_DIR}/user_modifiable/Device/STM32C552RET6/stm32c552xe_flash.ld")

# STM32Cube Build Analyzer looks for <workspace folder>/build/<preset>/<folder name>.elf/.map
# and does not ask CMake. Keep a copy under that name so it can show the memory usage.
get_filename_component(DIMMER_FOLDER_NAME "${CMAKE_CURRENT_SOURCE_DIR}" NAME)
if(NOT DIMMER_REV061_APP AND NOT DIMMER_FOLDER_NAME STREQUAL "LED_Dimmer")
 add_custom_command(TARGET LED_Dimmer POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different LED_Dimmer.elf "${DIMMER_FOLDER_NAME}.elf"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different LED_Dimmer.map "${DIMMER_FOLDER_NAME}.map"
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  VERBATIM)
endif()

# VS Code (STM32Cube extension): one CMake tree that also builds the bootloader and a
# debug image of manifest + app, so Build and Run/Debug work without extra scripts.
# Enabled by the "boot_app" preset in CMakeUserPresets.json; verify.ps1 leaves it OFF.
option(DIMMER_WITH_BOOTLOADER "Also build bootloader and LED_Dimmer.factory.elf (needs DIMMER_BOOT_LAYOUT)" OFF)
if(DIMMER_WITH_BOOTLOADER)
 if(NOT DIMMER_BOOT_LAYOUT)
  message(FATAL_ERROR "DIMMER_WITH_BOOTLOADER requires DIMMER_BOOT_LAYOUT=ON")
 endif()
 add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/bootloader" bootloader)
 find_package(Python3 REQUIRED COMPONENTS Interpreter)
 add_custom_command(TARGET LED_Dimmer POST_BUILD
  COMMAND ${CMAKE_OBJCOPY} -O binary LED_Dimmer.elf LED_Dimmer.bin
  COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_LIST_DIR}/bootloader/tools/package_image.py"
          LED_Dimmer.bin --version ${DIMMER_APP_VERSION_HEX} --output LED_Dimmer.ldimg
 # Manifest page + app as ELF at 0x08010000, so the debugger can load it like any image.
 # Linked without symbols (-s): the objcopy symbols (_binary_..._start) would otherwise
 # cover the app address range and hide the real symbols of LED_Dimmer.elf in the debugger.
 # No entry point either: .vscode/launch.json loads this image first and DimmerBoot.elf
 # last, so the debugger starts at the bootloader's Reset_Handler.
  COMMAND ${CMAKE_OBJCOPY} -I binary -O elf32-littlearm -B arm LED_Dimmer.factory.bin LED_Dimmer.factory.o
  COMMAND ${CMAKE_C_COMPILER} -nostdlib -nostartfiles -s
          "-T${CMAKE_CURRENT_LIST_DIR}/bootloader/tools/factory_image.ld"
          LED_Dimmer.factory.o -o LED_Dimmer.factory.elf
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  BYPRODUCTS LED_Dimmer.bin LED_Dimmer.ldimg LED_Dimmer.factory.bin LED_Dimmer.factory.o LED_Dimmer.factory.elf
  VERBATIM)
endif()

# Release files with the versions in their names (target "dimmer_release", also used by the
# GitHub release workflow): build/<preset>/release/, see docs/RELEASE.md.
if(DIMMER_WITH_BOOTLOADER)
 set(DIMMER_RELEASE_KIND "--dev")
 if(DIMMER_RELEASE)
  set(DIMMER_RELEASE_KIND "")
 endif()
 add_custom_target(dimmer_release
  COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_LIST_DIR}/tools/make_release.py"
          --build "${CMAKE_BINARY_DIR}" --out "${CMAKE_BINARY_DIR}/release"
          --app-version ${DIMMER_APP_VERSION} --boot-version ${DIMMER_BOOT_VERSION}
          ${DIMMER_RELEASE_KIND}
  DEPENDS LED_Dimmer DimmerBoot
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  COMMENT "Release files for application ${DIMMER_APP_VERSION}, bootloader ${DIMMER_BOOT_VERSION}"
  VERBATIM)
endif()
