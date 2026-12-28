OUTPUT_FORMAT("elf32-m68k") OUTPUT_ARCH(m68k) ENTRY(_start)
SECTIONS {
  .text 0x10C00000 : { *(.head) *(.text*) *(.rodata*) . = ALIGN(4); }
  _data_lma = .;
  .data 0x4000 : AT(_data_lma) { _data_start = .; *(.data*) . = ALIGN(4); _data_end = .; }
  .bss : { *(.bss*) *(COMMON) . = ALIGN(4); _bss_end = .; }
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
