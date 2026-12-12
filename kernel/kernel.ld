OUTPUT_FORMAT(elf32-i386)
ENTRY(start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
    . = 0x100000;
    .text : { KEEP(*(.start)) *(.text*) } :text
    .rodata : { *(.rodata*) } :text
    . = ALIGN(4096);
    .data : { *(.data*) } :data
    __bss = .;
    .bss (NOLOAD) : { *(.bss*) *(COMMON) } :data
    . = ALIGN(4096);
    __end = .;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
