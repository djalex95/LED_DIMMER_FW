#ifndef DIMMER_STORAGE_H
#define DIMMER_STORAGE_H
#include "dimmer.h"
#include "settings_store.h"
bool dimmer_storage_encode(const dimmer_snapshot *,settings_value *);
bool dimmer_storage_decode(const settings_value *,dimmer_snapshot *);
#endif
