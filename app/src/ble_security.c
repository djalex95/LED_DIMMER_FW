/**
 * @file ble_security.c
 * @brief Encoding of the BLE security settings, see ble_security.h.
 */
#include "ble_security.h"
#include <string.h>

void ble_security_default(ble_security *s) {
    if(!s) return;
    memset(s,0,sizeof *s);
    memcpy(s->pin,BLE_PIN_DEFAULT,BLE_PIN_LENGTH);
    s->secflags=BLE_SECFLAGS_DEFAULT;
}
bool ble_security_pin_valid(const char *pin, size_t length) {
    if(!pin || length!=BLE_PIN_LENGTH) return false;
    for(size_t i=0;i<length;i++) if(pin[i]<'0' || pin[i]>'9') return false;
    return true;
}
bool ble_security_pin_is_default(const ble_security *s) {
    return s && !memcmp(s->pin,BLE_PIN_DEFAULT,BLE_PIN_LENGTH);
}
bool ble_security_encode(const ble_security *s, settings_value *v) {
    if(!s || !v || !ble_security_pin_valid(s->pin,strnlen(s->pin,sizeof s->pin)) || s->secflags>BLE_SECFLAGS_MAX) return false;
    memset(v,0,sizeof *v);
    v->key=SETTINGS_KEY_BLE; v->schema=BLE_SECURITY_SCHEMA; v->length=BLE_SECURITY_ENCODED_SIZE;
    memcpy(v->data,s->pin,BLE_PIN_LENGTH);
    v->data[BLE_PIN_LENGTH]=s->secflags; v->data[7]=s->unbond_pending ? 1u : 0u;
    return true;
}
bool ble_security_decode(const settings_value *v, ble_security *s) {
    if(!v || !s || v->key!=SETTINGS_KEY_BLE || v->schema!=BLE_SECURITY_SCHEMA || v->length!=BLE_SECURITY_ENCODED_SIZE) return false;
    if(!ble_security_pin_valid((const char *)v->data,BLE_PIN_LENGTH) || v->data[6]>BLE_SECFLAGS_MAX || v->data[7]>1u) return false;
    memset(s,0,sizeof *s);
    memcpy(s->pin,v->data,BLE_PIN_LENGTH);
    s->secflags=v->data[6]; s->unbond_pending=v->data[7]!=0u;
    return true;
}

bool ble_security_load(store_result result,const settings_value *v,ble_security *s) {
    if(!s) return false;
    if(result==STORE_OK) return ble_security_decode(v,s);
    if(result!=STORE_EMPTY && result!=STORE_NOT_FOUND) return false;
    ble_security_default(s);
    s->unbond_pending=true;
    return true;
}
store_result ble_security_commit(ble_security *active,const ble_security *next,ble_security_write write) {
    settings_value v;
    if(!active || !write || !ble_security_encode(next,&v)) return STORE_INVALID;
    store_result result=write(&v);
    if(result==STORE_OK) *active=*next;
    return result;
}
