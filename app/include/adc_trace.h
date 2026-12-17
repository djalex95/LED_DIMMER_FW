#ifndef ADC_TRACE_H
#define ADC_TRACE_H
#include "ble_proto.h"

/* Control task owns sampling. BLE serializes its short requests against it. */
bool trace_pending(void);
void trace_sample(const uint16_t raw[6], uint32_t us);
void trace_finish(uint32_t ms);
void trace_fail(void);
ble_status trace_request(const uint8_t *args, size_t n, uint8_t *data, size_t *size);
#endif
