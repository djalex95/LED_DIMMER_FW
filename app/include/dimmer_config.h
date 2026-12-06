/**
 * @file dimmer_config.h
 * @brief Fixed parameters of the dimmer (channels, levels, button timing).
 */
#ifndef DIMMER_CONFIG_H
#define DIMMER_CONFIG_H
/** @brief Number of output channels. */
#define DIMMER_CHANNELS 4u
/** @brief 100 % in brightness units (unit = 0.01 percent). */
#define DIMMER_FULL_SCALE 10000u /* 0.01 percent */
/** @brief Default low-light level (5 %). */
#define DIMMER_LOW_LIGHT 500u
/** @brief Lowest brightness a channel can be dimmed to (1 %). */
#define DIMMER_MIN_LIGHT 100u
/** @brief Button debounce time in ms. */
#define DIMMER_DEBOUNCE_MS 30u
/** @brief Maximum gap between two clicks of a double click in ms. */
#define DIMMER_DOUBLE_MS 350u
/** @brief Press duration that counts as a long press / starts dimming, in ms. */
#define DIMMER_HOLD_MS 600u
/** @brief Duration of a full dimming ramp (MIN to MAX) in ms. */
#define DIMMER_RAMP_MS 4000u
/** @brief Delay after the last change before settings are saved, in ms. */
#define DIMMER_SAVE_DELAY_MS 10000u
/** @brief Period of the control task (buttons, ramps, restore), in ms. */
#define DIMMER_CONTROL_TICK_MS 5u
#endif
