bits 32

section .text
global irq0_stub
global irq1_stub
global interrupt_halt_stub
extern pit_irq_handler
extern keyboard_irq_handler

irq0_stub:
    pusha
    cld
    call pit_irq_handler
    popa
    iretd

irq1_stub:
    pusha
    cld
    call keyboard_irq_handler
    popa
    iretd

interrupt_halt_stub:
    cli
.halt:
    hlt
    jmp .halt

section .note.GNU-stack noalloc noexec nowrite progbits
