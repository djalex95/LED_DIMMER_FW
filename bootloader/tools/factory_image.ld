/* Wraps LED_Dimmer.factory.bin (manifest page + app) into an ELF at 0x08010000,
   so a debugger can program it like any other image. Used by firmware.cmake:
   objcopy turns the .bin into an object whose .data section holds the bytes;
   this script places that section at the manifest page and drops everything else.
   firmware.cmake links it with -s (no symbols) and it has no entry point: debuggers
   must load it before DimmerBoot.elf, whose entry then sets the start address. */
SECTIONS
{
  .factory 0x08010000 : { KEEP(*(.data)) }
  /DISCARD/ : { *(*) }
}
