/* File offset = address - __ImageBase, as in the programs that NT already loads. 0x260 = elf2pe.py HEADERS. */
ENTRY(ProgramEntry)
SECTIONS
{
    __ImageBase = ABSOLUTE(IMAGE_BASE);
    . = IMAGE_BASE + 0x260;
    .text  : ALIGN(32) { *(.text .text.*) . = ALIGN(32); }
    .rdata : ALIGN(32) { *(.rodata .rodata.*) . = ALIGN(32); }
    .data  : ALIGN(32) { *(.toc) KEEP(*(.got1)) *(.data .data.* .sdata .sdata.*) *(.bss .bss.* .sbss .sbss.* COMMON)
                         BYTE(0) . = ALIGN(32); }
    .idata : ALIGN(32) { KEEP(*(.idata)) }
    /DISCARD/ : { *(.comment) *(.gnu.attributes) *(.eh_frame) *(.note*) }
}
