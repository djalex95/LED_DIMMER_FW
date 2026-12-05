#ifndef CAN_CONFIG_H
#define CAN_CONFIG_H
/* Development identity, matching the companion Cerbo driver's namespace.
   These defaults are NOT an assigned manufacturer/unique product identity.
   Override both for deployment; explicitly unique 21-bit IDs per device. */
#ifndef DIMMER_CAN_MANUFACTURER
#define DIMMER_CAN_MANUFACTURER 2042u
#endif
#ifndef DIMMER_CAN_UNIQUE_NUMBER
#define DIMMER_CAN_UNIQUE_NUMBER 0u /* 0: UID hash for bench tests, not guaranteed unique. */
#endif
#define DIMMER_CAN_PREFERRED_ADDRESS 40u
#define DIMMER_CAN_RX_DEPTH 128u
#endif
