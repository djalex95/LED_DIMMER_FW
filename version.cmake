# Firmware versions for CMake, read from app/include/dimmer_version.h (single source).
#
# Sets in the including scope:
#   DIMMER_APP_VERSION       "0.2.0"     application version text
#   DIMMER_APP_VERSION_HEX   "0x000200"  application version 0x00MMmmpp (manifest of the .ldimg)
#   DIMMER_BOOT_VERSION      "1.1.0"     bootloader version text
#   DIMMER_BOOT_VERSION_HEX  "0x010100"  bootloader version 0x00MMmmpp
# Option DIMMER_RELEASE: release build (no "-dev" suffix in the version strings
# reported on CAN). Set ON only by the GitHub release workflow.
# Included by firmware.cmake (application tree) and bootloader/CMakeLists.txt.
include_guard(DIRECTORY)

set(_dimmer_version_header "${CMAKE_CURRENT_LIST_DIR}/app/include/dimmer_version.h")
# Re-run configure when the header changes, so file names and manifest follow it.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_dimmer_version_header}")
file(STRINGS "${_dimmer_version_header}" _dimmer_version_lines
     REGEX "^#define DIMMER_(APP|BOOT)_VERSION_(MAJOR|MINOR|PATCH) +[0-9]+$")
foreach(_part APP_VERSION_MAJOR APP_VERSION_MINOR APP_VERSION_PATCH BOOT_VERSION_MAJOR BOOT_VERSION_MINOR BOOT_VERSION_PATCH)
  set(_value "")
  foreach(_line IN LISTS _dimmer_version_lines)
    if(_line MATCHES "^#define DIMMER_${_part} +([0-9]+)$")
      set(_value "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  if(_value STREQUAL "" OR _value GREATER 255)
    message(FATAL_ERROR "dimmer_version.h: DIMMER_${_part} missing or > 255")
  endif()
  set(_DIMMER_${_part} "${_value}")
endforeach()

set(DIMMER_APP_VERSION "${_DIMMER_APP_VERSION_MAJOR}.${_DIMMER_APP_VERSION_MINOR}.${_DIMMER_APP_VERSION_PATCH}")
set(DIMMER_BOOT_VERSION "${_DIMMER_BOOT_VERSION_MAJOR}.${_DIMMER_BOOT_VERSION_MINOR}.${_DIMMER_BOOT_VERSION_PATCH}")
math(EXPR DIMMER_APP_VERSION_HEX
     "(${_DIMMER_APP_VERSION_MAJOR} << 16) | (${_DIMMER_APP_VERSION_MINOR} << 8) | ${_DIMMER_APP_VERSION_PATCH}"
     OUTPUT_FORMAT HEXADECIMAL)
math(EXPR DIMMER_BOOT_VERSION_HEX
     "(${_DIMMER_BOOT_VERSION_MAJOR} << 16) | (${_DIMMER_BOOT_VERSION_MINOR} << 8) | ${_DIMMER_BOOT_VERSION_PATCH}"
     OUTPUT_FORMAT HEXADECIMAL)

option(DIMMER_RELEASE "Release build: version strings without -dev (set by the release workflow)" OFF)
# CubeMX uses debug_GCC_<MCU> for the shared preset, even when building
# production images. DIMMER_RELEASE must always override the preset name.
string(TOLOWER "${CMAKE_BUILD_TYPE}" _dimmer_build_type)
set(DIMMER_DEBUG_BUILD OFF)
if(NOT DIMMER_RELEASE AND _dimmer_build_type MATCHES "^debug(_|$)")
  set(DIMMER_DEBUG_BUILD ON)
endif()
message(STATUS "LED dimmer: application ${DIMMER_APP_VERSION}, bootloader ${DIMMER_BOOT_VERSION}, release ${DIMMER_RELEASE}")
