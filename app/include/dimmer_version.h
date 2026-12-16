/**
 * @file dimmer_version.h
 * @brief Single source of the firmware versions (application and bootloader).
 *
 * Both versions follow Semantic Versioning (MAJOR.MINOR.PATCH) and are
 * maintained independently:
 * - Application: raise for every release. The Git tag of a release must be
 *   "v" + application version (e.g. v0.2.0); the release workflow checks this.
 * - Bootloader: raise only when the bootloader itself changes.
 *
 * The numbers are also read by version.cmake (file names of the build outputs,
 * manifest version of the .ldimg image) and by review/verify.ps1, so keep the
 * "#define NAME value" form of the six *_MAJOR/_MINOR/_PATCH lines.
 *
 * Build kind: release builds (GitHub release workflow, CMake option
 * DIMMER_RELEASE=ON) define DIMMER_RELEASE; all other builds append "-dev" to
 * the version strings so a test build is never mistaken for a release.
 */
#ifndef DIMMER_VERSION_H
#define DIMMER_VERSION_H
#define BOARD_REVISION 0x000601u

/* ----------------------------------------------------------- edit here only */
#define DIMMER_APP_VERSION_MAJOR 0
#define DIMMER_APP_VERSION_MINOR 3
#define DIMMER_APP_VERSION_PATCH 2

#define DIMMER_BOOT_VERSION_MAJOR 1
#define DIMMER_BOOT_VERSION_MINOR 3
#define DIMMER_BOOT_VERSION_PATCH 2
/* -------------------------------------------------------------------------- */

/** @brief Packs MAJOR.MINOR.PATCH into the numeric form 0x00MMmmpp used on CAN and in the manifest. */
#define DIMMER_VERSION_NUMBER(major, minor, patch) \
    ((((unsigned long)(major) & 0xFFu) << 16) | (((unsigned long)(minor) & 0xFFu) << 8) | ((unsigned long)(patch) & 0xFFu))

/** @brief Application version 0x00MMmmpp (INFO reply, .ldimg manifest). */
#define DIMMER_APP_VERSION \
    ((uint32_t)DIMMER_VERSION_NUMBER(DIMMER_APP_VERSION_MAJOR, DIMMER_APP_VERSION_MINOR, DIMMER_APP_VERSION_PATCH))
/** @brief Bootloader version 0x00MMmmpp (INFO reply, boot info block, minimum version check). */
#define DIMMER_BOOT_VERSION \
    ((uint32_t)DIMMER_VERSION_NUMBER(DIMMER_BOOT_VERSION_MAJOR, DIMMER_BOOT_VERSION_MINOR, DIMMER_BOOT_VERSION_PATCH))

#define DIMMER_VERSION_STR_(x) #x
/** @brief Turns a macro value into a string literal. */
#define DIMMER_VERSION_STR(x) DIMMER_VERSION_STR_(x)

/** @brief "-dev" for local/test builds, empty for release builds. */
#ifdef DIMMER_RELEASE
#define DIMMER_VERSION_SUFFIX ""
#else
#define DIMMER_VERSION_SUFFIX "-dev"
#endif

/** @brief Application version text, e.g. "0.2.0" or "0.2.0-dev" (NMEA 2000 product info). */
#define DIMMER_APP_VERSION_TEXT                                                                         \
    DIMMER_VERSION_STR(DIMMER_APP_VERSION_MAJOR) "." DIMMER_VERSION_STR(DIMMER_APP_VERSION_MINOR) "."   \
    DIMMER_VERSION_STR(DIMMER_APP_VERSION_PATCH) DIMMER_VERSION_SUFFIX
/** @brief Bootloader version text, e.g. "1.1.0" or "1.1.0-dev". */
#define DIMMER_BOOT_VERSION_TEXT                                                                        \
    DIMMER_VERSION_STR(DIMMER_BOOT_VERSION_MAJOR) "." DIMMER_VERSION_STR(DIMMER_BOOT_VERSION_MINOR) "." \
    DIMMER_VERSION_STR(DIMMER_BOOT_VERSION_PATCH) DIMMER_VERSION_SUFFIX

#endif
