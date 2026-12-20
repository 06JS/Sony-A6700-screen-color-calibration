ENTRY(kick_entry)
SECTIONS
{
  . = 0x00597300;
  .text : { *(.text.stubs) *(.text*) *(.rodata*) }
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.ARM.attributes) *(.comment) *(.note*) *(.eh_frame*) }
}
