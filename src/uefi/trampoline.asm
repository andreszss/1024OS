bits 64

section .text
global uefi_trampoline_start
global uefi_trampoline_end

; Entry: rdi = kernel entry (32-bit phys), rsi = mbi_addr (32-bit phys), rdx = self phys base
; Must be copied to a 32-bit identity-mapped page before invocation.
align 16
uefi_trampoline_start:
    cli

    ; Patch GDT descriptor base = rdx + (gdt32 - uefi_trampoline_start)
    lea rax, [rdx + (gdt32 - uefi_trampoline_start)]
    mov [rdx + (gdt32_ptr_base - uefi_trampoline_start)], rax
    lgdt [rdx + (gdt32_ptr - uefi_trampoline_start)]

    ; Far return into 32-bit compatibility mode (CS = 0x08)
    lea rax, [rdx + (compat32 - uefi_trampoline_start)]
    push qword 0x08
    push rax
    retfq

bits 32
align 16
compat32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    ; Disable paging (CR0.PG = 0)
    mov eax, cr0
    and eax, 0x7FFFFFFF
    mov cr0, eax

    ; Disable long mode (IA32_EFER.LME = 0)
    mov ecx, 0xC0000080
    rdmsr
    and eax, 0xFFFFFEFF
    wrmsr

    ; Disable PAE (CR4.PAE = 0)
    mov eax, cr4
    and eax, 0xFFFFFFDF
    mov cr4, eax

    ; Reload temporary stack below 1 MiB before jumping to kernel _start
    mov esp, 0x0009F000

    ; Multiboot1 handoff: EAX = magic, EBX = MultibootInfo*
    mov eax, 0x2BADB002
    mov ebx, esi
    jmp edi

align 16
gdt32:
    dq 0x0000000000000000     ; 0x00: null
    dq 0x00CF9A000000FFFF     ; 0x08: 32-bit code (flat 4 GiB)
    dq 0x00CF92000000FFFF     ; 0x10: 32-bit data (flat 4 GiB)
gdt32_end:

align 8
gdt32_ptr:
    dw gdt32_end - gdt32 - 1
gdt32_ptr_base:
    dq 0

uefi_trampoline_end:

section .note.GNU-stack noalloc noexec nowrite progbits
