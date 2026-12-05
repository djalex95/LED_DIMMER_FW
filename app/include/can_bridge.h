#ifndef CAN_BRIDGE_H
#define CAN_BRIDGE_H
#include "dimmer_runtime.h"
#include "n2k.h"
/* Owner calls execute synchronously: success means executed, not queued. */
typedef dimmer_result (*can_execute_fn)(void *,const dimmer_command *);
typedef void (*can_state_fn)(void *,dimmer_channel [DIMMER_CHANNELS]);
typedef struct { n2k_node *node; void *context; can_execute_fn execute; can_state_fn state; } can_bridge;
bool can_bridge_output(void *,uint8_t,bool,uint8_t);
void can_bridge_publish(can_bridge *);
/* Private directed PGN 61184, schema 1; see CAN_INTEGRATION.md. */
void can_bridge_message(void *,const n2k_message *);
#endif
