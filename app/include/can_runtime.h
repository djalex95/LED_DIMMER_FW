#ifndef CAN_RUNTIME_H
#define CAN_RUNTIME_H
#include <stdbool.h>
#include <stdint.h>
bool can_runtime_start(void);
bool can_runtime_error(void);
bool can_runtime_activity(uint32_t now);
#endif
