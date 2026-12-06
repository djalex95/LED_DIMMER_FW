/* Wraps LED_Dimmer.factory.bin (manifest page + app) into an ELF at 0x08010000,
   so a debugger can program it like any other image. Used by firmware.cmake. */
SECTIONS
{
  .factory 0x08010000 : { KEEP(*(.data)) }
  /DISCARD/ : { *(*) }
}
