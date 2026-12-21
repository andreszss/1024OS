ENTRY(efi_main)
OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)

SECTIONS
{
    . = 0x1000;

    .text ALIGN(0x1000) : {
        *(.text.efi_main)
        *(.text .text.*)
        *(.rodata .rodata.*)
    }

    .data ALIGN(0x1000) : {
        *(.data .data.*)
        *(.data.rel.ro .data.rel.ro.*)
    }

    .got ALIGN(8) : {
        *(.got .got.plt)
    }

    .bss ALIGN(16) : {
        *(.bss .bss.*)
        *(COMMON)
    }

    .rela.dyn ALIGN(8) : {
        *(.rela.*)
    }

    /DISCARD/ : {
        *(.eh_frame)
        *(.comment)
        *(.note.*)
        *(.interp)
    }
}
