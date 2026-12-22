ENTRY(_start)
SECTIONS {
    . = 0x320000;
    .text : { *(.text*) *(.rodata*) }
    .data : { *(.data*) }
    .bss  : { *(.bss*) }
}
