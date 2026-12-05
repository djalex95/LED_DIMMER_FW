#ifndef CAN_BRIDGE_H
#define CAN_BRIDGE_H
#include "dimmer_runtime.h"
#include "n2k.h"
#include "boot_shared.h"
/* Owner calls execute synchronously: success means executed, not queued. */
typedef dimmer_result (*can_execute_fn)(void *,const dimmer_command *);
typedef void (*can_state_fn)(void *,dimmer_channel [DIMMER_CHANNELS]);
/* Firmware identity for the update protocol (schema 2), filled by the owner at start. */
typedef struct {
    bool boot_present;     /* running from the boot slot behind a bootloader with info block */
    uint32_t boot_version, app_version, app_length;
} can_boot_info;
typedef struct {
    n2k_node *node; void *context; can_execute_fn execute; can_state_fn state;
    can_boot_info boot;
    bool enter_update;     /* set by ENTER: owner resets into the bootloader after the reply */
} can_bridge;
bool can_bridge_output(void *,uint8_t,bool,uint8_t);
void can_bridge_publish(can_bridge *);
/* Private directed PGN 61184, schema 1 (CAN_INTEGRATION.md) and update schema 2
   (CAN_UPDATE_PROTOCOL.md: INFO and ENTER only, transfer is bootloader-only). */
void can_bridge_message(void *,const n2k_message *);
#endif
