/* Wraps LED_Dimmer.factory.bin (manifest page + app) into an ELF at 0x08010000,
   so a debugger can program it like any other image. Used by firmware.cmake:
   objcopy turns the .bin into an object whose .data section holds the bytes;
   this script places that section at the manifest page and drops everything else. */
SECTIONS
{
  .factory 0x08010000 : { KEEP(*(.data)) }
  /DISCARD/ : { *(*) }
}
