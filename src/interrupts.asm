bits 32

section .text
global irq0_stub
global irq1_stub
global irq12_stub
global syscall_stub
global interrupt_halt_stub
global isr0
global isr1
global isr2
global isr3
global isr4
global isr5
global isr6
global isr7
global isr8
global isr9
global isr10
global isr11
global isr12
global isr13
global isr14
global isr15
global isr16
global isr17
global isr18
global isr19
global isr20
global isr21
global isr22
global isr23
global isr24
global isr25
global isr26
global isr27
global isr28
global isr29
global isr30
global isr31
extern pit_irq_handler
extern keyboard_irq_handler
extern mouse_irq_handler
extern syscall_handler
extern exception_handler

%macro ISR_NOERR 1
isr%1:
    push dword 0
    push dword %1
    jmp exception_common
%endmacro

%macro ISR_ERR 1
isr%1:
    push dword %1
    jmp exception_common
%endmacro

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR 8
ISR_NOERR 9
ISR_ERR 10
ISR_ERR 11
ISR_ERR 12
ISR_ERR 13
ISR_ERR 14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR 17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR 21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR 29
ISR_ERR 30
ISR_NOERR 31

exception_common:
    pusha
    cld
    push dword [esp + 36]
    push dword [esp + 36]
    call exception_handler

irq0_stub:
    pusha
    cld
    push esp
    call pit_irq_handler
    mov esp, eax
    popa
    iretd

irq1_stub:
    pusha
    cld
    call keyboard_irq_handler
    popa
    iretd

irq12_stub:
    pusha
    cld
    call mouse_irq_handler
    popa
    iretd

syscall_stub:
    push ecx
    push ebx
    push eax
    call syscall_handler
    add esp, 12
    iretd

interrupt_halt_stub:
    cli
.halt:
    hlt
    jmp .halt

section .note.GNU-stack noalloc noexec nowrite progbits
