bits 32

section .text
%define C_SYM(name) name

global C_SYM(irq0_stub)
global C_SYM(irq1_stub)
global C_SYM(irq12_stub)
global C_SYM(syscall_stub)
global C_SYM(interrupt_halt_stub)
%assign vector 0
%rep 32
global C_SYM(isr %+ vector)
%assign vector vector + 1
%endrep
extern C_SYM(pit_irq_handler)
extern C_SYM(keyboard_irq_handler)
extern C_SYM(mouse_irq_handler)
extern C_SYM(syscall_handler)
extern C_SYM(exception_handler)

%macro ISR_NOERR 1
C_SYM(isr%1):
    push dword 0
    push dword %1
    jmp exception_common
%endmacro

%macro ISR_ERR 1
C_SYM(isr%1):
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
    call C_SYM(exception_handler)

C_SYM(irq0_stub):
    pusha
    cld
    push esp
    call C_SYM(pit_irq_handler)
    mov esp, eax
    popa
    iretd

C_SYM(irq1_stub):
    pusha
    cld
    call C_SYM(keyboard_irq_handler)
    popa
    iretd

C_SYM(irq12_stub):
    pusha
    cld
    call C_SYM(mouse_irq_handler)
    popa
    iretd

C_SYM(syscall_stub):
    push ecx
    push ebx
    push eax
    call C_SYM(syscall_handler)
    add esp, 12
    iretd

interrupt_halt_stub:
    cli
.halt:
    hlt
    jmp .halt

%if !WIN32
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
