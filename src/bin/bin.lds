ENTRY(_start)
SECTIONS {
    . = 0x300000;
    .text : { *(.text*) *(.rodata*) }
    .data : { *(.data*) }
    .bss  : { *(.bss*) }
}
