#ifndef OUTPUT_REV061_H
#define OUTPUT_REV061_H
#include "output_stage.h"
#include "output_config.h"
void rev061_all_off(void);
void rev061_service(uint32_t now);
bool rev061_configure(const output_config *cfg);
bool rev061_config_allowed(const output_config *cfg);
dimmer_result rev061_ack(void *, unsigned channel);
#endif
