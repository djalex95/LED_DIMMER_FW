#ifndef REV061_IO_H
#define REV061_IO_H
#include "ina301_guard.h"
ina301_io rev061_adapter(bool (*off)(void *,uint32_t));
bool rev061_adc_start(void);
bool rev061_scan(volatile uint16_t raw[6]);
uint32_t rev061_alerts(void);
uint32_t rev061_buttons(void);
uint32_t rev061_code(void);
void rev061_edge(unsigned channel);
#endif
