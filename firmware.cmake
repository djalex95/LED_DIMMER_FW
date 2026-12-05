# Application-owned build integration. Include once at the END of generated/CMakeLists.txt.
set(DIMMER_APP_DIR "${CMAKE_CURRENT_LIST_DIR}/app")
target_sources(LED_Dimmer PRIVATE "${DIMMER_APP_DIR}/src/dimmer.c" "${DIMMER_APP_DIR}/src/current_average.c" "${DIMMER_APP_DIR}/src/dimmer_runtime.c")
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
 "${DIMMER_N2K_DIR}/ports/stm32/n2k_stm32_hal2.c")
target_include_directories(LED_Dimmer PRIVATE "${DIMMER_N2K_DIR}/ports/stm32")

option(DIMMER_BOOT_LAYOUT "Link application behind the reviewed bootloader layout" OFF)
if(DIMMER_BOOT_LAYOUT)
 target_link_options(LED_Dimmer PRIVATE "-Wl,--defsym=DIMMER_APP_IMAGE=1")
endif()

# The user linker file is also an input: changing it must trigger a relink.
set_property(TARGET LED_Dimmer APPEND PROPERTY LINK_DEPENDS
 "${CMAKE_CURRENT_SOURCE_DIR}/user_modifiable/Device/STM32C552RET6/stm32c552xe_flash.ld")
