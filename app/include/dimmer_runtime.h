#ifndef DIMMER_RUNTIME_H
#define DIMMER_RUNTIME_H
#include "dimmer.h"
typedef enum { DIMMER_CMD_SET, DIMMER_CMD_RESET_FAULT, DIMMER_CMD_CONFIGURE } dimmer_command_kind;
typedef struct { dimmer_command_kind kind; uint32_t request_id; unsigned channel; bool on; uint16_t brightness; uint16_t low_light; bool boot_max; } dimmer_command;
typedef struct { uint32_t request_id; unsigned channel; dimmer_result result; } dimmer_reply;
void dimmer_runtime_start(void);
/* Task context only. Single future protocol router owns the reply stream.
   True means QUEUED, never APPLIED. No blocking. */
bool dimmer_runtime_submit(const dimmer_command *);
bool dimmer_runtime_reply(dimmer_reply *);
/* Task context only, separate from the command queue so queue-full cannot hide a trip. */
void dimmer_runtime_trip(unsigned channel, uint32_t faults);
void dimmer_runtime_get_state(dimmer_channel out[DIMMER_CHANNELS]);
#endif
