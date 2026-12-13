/**
 * @file factory_reset.c
 * @brief Factory reset levels and power-on reset button, see factory_reset.h.
 */
#include "factory_reset.h"
#include "settings_store.h"
#include "output_config.h"
#include "ble_security.h"

uint32_t factory_reset_keys(factory_level level) {
    const uint32_t comm=(1u<<SETTINGS_KEY_N2K)|(1u<<SETTINGS_KEY_BLE);
    switch(level) {
    case FACTORY_COMM: return comm;
    case FACTORY_SETTINGS: return comm|(1u<<SETTINGS_KEY_DIMMER);
    case FACTORY_ALL: return comm|(1u<<SETTINGS_KEY_DIMMER)|(1u<<SETTINGS_KEY_OUTPUT);
    default: return 0u;
    }
}
void factory_button_start(factory_button *b, bool pressed, uint32_t now) {
    if(!b) return;
    b->active=pressed; b->hidden=pressed; b->since=now;
}
bool factory_button_poll(factory_button *b, bool pressed, uint32_t now, bool *hide, bool *led) {
    bool fire=false, blink=false;
    if(b) {
        if(!pressed) { b->active=false; b->hidden=false; }
        else if(b->active) {
            uint32_t held=now-b->since;
            if(held>=FACTORY_BUTTON_HOLD_MS) { b->active=false; fire=true; }
            else if(held>=FACTORY_BUTTON_BLINK_MS) blink=((held/125u)&1u)==0u;
        }
    }
    if(hide) *hide=b && b->hidden;
    if(led) *led=blink;
    return fire;
}
