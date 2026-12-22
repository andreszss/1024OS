bits 32                         ; The Multiboot bootloader enters directly in 32-bit mode
section .multiboot
    align 4
    dd 0x1BADB002               ; Magic number so QEMU recognizes the kernel
    dd 0x07                     ; Align modules/memory and request graphics mode
    dd - (0x1BADB002 + 0x07)    ; Checksum
    dd 0                         ; Request linear graphics mode
    dd 1920                      ; Preferred VBE resolution (up to Full HD)
    dd 1080
    dd 32

section .text
global _start
extern kernel_main              ; Declare the function in kernel.c

_start:
    ; --- ENVIRONMENT SETUP ---
    cli                         ; Disable interrupts to avoid reboots
    mov esp, stack_space        ; Set up the stack pointer
    
    ; --- JUMP TO KERNEL ---
    push ebx                    ; Second argument: Multiboot information
    push eax                    ; First argument: Multiboot magic
    call kernel_main            ; Call the C function

    ; --- SAFETY LOOP ---
hang:
    hlt                         ; Halt the processor if the kernel returns
    jmp hang

section .bss
resb 8192                       ; Reserve 8KB for the stack (stack)
stack_space:

%if !WIN32
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
