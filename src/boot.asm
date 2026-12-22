bits 32                         ; El bootloader Multiboot entra directamente en 32 bits
section .multiboot
    align 4
    dd 0x1BADB002               ; Número mágico para que QEMU reconozca el kernel
    dd 0x07                     ; Alinear módulos, memoria y solicitar modo gráfico
    dd - (0x1BADB002 + 0x07)    ; Checksum
    dd 0                         ; Solicitar modo gráfico lineal
    dd 800                       ; Resolución VBE preferida (SVGA)
    dd 600
    dd 32

section .text
global _start
extern kernel_main              ; Declaramos la función que está en tu kernel.c

_start:
    ; --- PREPARACIÓN DEL ENTORNO ---
    cli                         ; Desactivamos interrupciones para evitar reinicios
    mov esp, stack_space        ; Configuramos el puntero de pila (stack)
    
    ; --- SALTO AL KERNEL ---
    push ebx                    ; Segundo argumento: información Multiboot
    push eax                    ; Primer argumento: magic Multiboot
    call kernel_main            ; Llamamos a tu función en C

    ; --- BUCLE DE SEGURIDAD ---
hang:
    hlt                         ; Detiene el procesador si el kernel termina
    jmp hang

section .bss
resb 8192                       ; Reservamos 8KB para la pila (stack)
stack_space:

%if !WIN32
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
