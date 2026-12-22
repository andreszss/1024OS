[BITS 16]
[ORG 0x7C00]

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti

    mov [boot_drive], dl

    mov si, msg_banner
    call puts

    call boot_countdown

    ; Query E820 memory map into 0x5000 (24-byte entries)
    call query_e820

    ; Read ISO9660 PVD (LBA 16) to 0xA000
    mov dword [dap_lba_lo], 16
    mov dword [dap_lba_hi], 0
    mov word [dap_cnt], 1
    mov word [dap_off], 0xA000
    mov word [dap_seg], 0
    call read_sectors
    jc err_disk

    ; Root directory record is at PVD + 156
    mov eax, [0xA000 + 156 + 2]    ; extent LBA
    mov ecx, [0xA000 + 156 + 10]   ; data length
    add ecx, 2047
    shr ecx, 11                    ; sectors
    mov [dap_lba_lo], eax
    mov [dap_cnt], cx
    mov word [dap_off], 0xA000
    mov word [dap_seg], 0
    call read_sectors
    jc err_disk

    ; Scan root directory at 0xA000 for "1024"
    mov bx, 0xA000
.scan_dir:
    movzx cx, byte [bx]            ; record length
    test cx, cx
    jnz .check_entry
    ; Zero padding at end of 2048-byte sector: advance to next sector
    add bx, 2048
    and bx, 0xF800
    cmp bx, 0xC000
    jb .scan_dir
    jmp err_not_found
.check_entry:
    movzx ax, byte [bx + 32]       ; file id length
    cmp ax, 4
    jb .next_entry
    cmp dword [bx + 33], 0x34323031 ; "1024"
    jne .next_entry
    cmp ax, 4
    je .found_kernel
    cmp byte [bx + 37], ';'
    je .found_kernel
    cmp byte [bx + 37], '.'
    je .found_kernel
.next_entry:
    add bx, cx
    cmp bx, 0xC000
    jb .scan_dir
    jmp err_not_found

.found_kernel:
    mov eax, [bx + 2]              ; kernel LBA
    mov [kernel_lba], eax
    mov eax, [bx + 10]             ; kernel size in bytes
    mov [kernel_size], eax

    mov si, msg_loading
    call puts
    mov eax, [kernel_size]
    call put_dec
    mov si, msg_bytes
    call puts

    ; Load kernel to 0x10000 (segment 0x1000), 1 sector (2048B) at a time
    mov eax, [kernel_size]
    add eax, 2047
    shr eax, 11                    ; total sectors
    mov ecx, eax
    mov eax, [kernel_lba]
    mov dx, 0x1000                 ; target segment
.load_loop:
    push ecx
    push eax
    push dx
    mov [dap_lba_lo], eax
    mov dword [dap_lba_hi], 0
    mov word [dap_cnt], 1
    mov word [dap_off], 0
    mov [dap_seg], dx
    call read_sectors
    jc err_disk
    pop dx
    pop eax
    pop ecx
    inc eax
    add dx, 0x0080                 ; +2048 bytes (0x800 >> 4)
    loop .load_loop

    ; Enable Fast A20
    in al, 0x92
    or al, 2
    out 0x92, al

    ; Switch to 32-bit Protected Mode
    cli
    lgdt [gdt_desc]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x08:pm_entry

err_disk:
    mov si, msg_err_disk
    call puts
    jmp halt_forever

err_not_found:
    mov si, msg_err_nf
    call puts
halt_forever:
    cli
    hlt
    jmp halt_forever

; ---------------------------------------------------------------------------
; 16-bit helpers
; ---------------------------------------------------------------------------
puts:
    lodsb
    test al, al
    jz .done
    mov ah, 0x0E
    xor bh, bh
    int 0x10
    jmp puts
.done:
    ret

put_dec:
    pusha
    mov cx, 0
    mov ebx, 10
.div_loop:
    xor edx, edx
    div ebx
    push dx
    inc cx
    test eax, eax
    jnz .div_loop
.print_loop:
    pop ax
    add al, '0'
    mov ah, 0x0E
    xor bh, bh
    int 0x10
    loop .print_loop
    popa
    ret

read_sectors:
    mov ah, 0x42
    mov dl, [boot_drive]
    mov si, dap
    int 0x13
    ret

boot_countdown:
    mov si, msg_countdown
    call puts
    mov cx, 5
.sec_loop:
    push cx
    mov al, cl
    add al, '0'
    mov ah, 0x0E
    xor bh, bh
    int 0x10
    mov si, msg_dots
    call puts

    ; Wait ~1 second (18 BIOS ticks) while polling keyboard
    xor ah, ah
    int 0x1A
    add dx, 18
    mov bx, dx
.tick_wait:
    mov ah, 0x01
    int 0x16
    jnz .key_hit
    xor ah, ah
    int 0x1A
    cmp dx, bx
    jb .tick_wait
    pop cx
    loop .sec_loop
    mov si, msg_crlf
    call puts
    ret

.key_hit:
    pop cx
    xor ah, ah
    int 0x16
    cmp al, 13                     ; Enter = boot immediately
    je .boot_now
    mov si, msg_shell_intro
    call puts
.shell_prompt:
    mov si, msg_ok
    call puts
    mov di, cmd_buf
    xor cx, cx
.read_char:
    xor ah, ah
    int 0x16
    cmp al, 13
    je .exec_cmd
    cmp al, 8
    je .backspace
    cmp al, 32
    jb .read_char
    cmp cx, 30
    jae .read_char
    stosb
    inc cx
    mov ah, 0x0E
    xor bh, bh
    int 0x10
    jmp .read_char
.backspace:
    test cx, cx
    jz .read_char
    dec di
    dec cx
    mov si, msg_bs
    call puts
    jmp .read_char
.exec_cmd:
    mov byte [di], 0
    mov si, msg_crlf
    call puts
    test cx, cx
    jz .shell_prompt
    mov si, cmd_buf
    mov di, cmd_boot
    call strcmp_16
    je .boot_now
    mov si, cmd_buf
    mov di, cmd_help
    call strcmp_16
    je .do_help
    mov si, cmd_buf
    mov di, cmd_qmark
    call strcmp_16
    je .do_help
    mov si, cmd_buf
    mov di, cmd_reboot
    call strcmp_16
    je .do_reboot
    mov si, msg_unknown
    call puts
    jmp .shell_prompt
.do_help:
    mov si, msg_help
    call puts
    jmp .shell_prompt
.do_reboot:
    mov al, 0xFE
    out 0x64, al
    jmp halt_forever
.boot_now:
    mov si, msg_crlf
    call puts
    ret

strcmp_16:
    lodsb
    scasb
    jne .ne
    test al, al
    jnz strcmp_16
    ret
.ne:
    ret

query_e820:
    xor ebx, ebx
    mov di, 0x5000
    xor bp, bp
.e820_loop:
    mov eax, 0xE820
    mov ecx, 24
    mov edx, 0x534D4150
    int 0x15
    jc .e820_done
    cmp eax, 0x534D4150
    jne .e820_done
    inc bp
    add di, 24
    test ebx, ebx
    jnz .e820_loop
.e820_done:
    mov [e820_count], bp
    ret

; ---------------------------------------------------------------------------
; 32-bit Protected Mode ELF32 loader + Multiboot1 handoff
; ---------------------------------------------------------------------------
[BITS 32]
pm_entry:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x90000

    ; ELF32 header is at 0x10000
    mov esi, 0x10000
    mov eax, [esi + 24]            ; e_entry
    mov [elf_entry], eax
    mov ebx, [esi + 28]            ; e_phoff
    add ebx, esi                   ; phdr pointer
    movzx ecx, word [esi + 44]     ; e_phnum
    movzx edx, word [esi + 42]     ; e_phentsize

.ph_loop:
    test ecx, ecx
    jz .ph_done
    cmp dword [ebx], 1             ; PT_LOAD
    jne .ph_next

    push ecx
    push edx
    mov esi, [ebx + 4]             ; p_offset
    add esi, 0x10000
    mov edi, [ebx + 12]            ; p_paddr
    mov ecx, [ebx + 16]            ; p_filesz
    rep movsb

    mov ecx, [ebx + 20]            ; p_memsz
    sub ecx, [ebx + 16]            ; - p_filesz
    jbe .ph_zero_done
    xor al, al
    rep stosb
.ph_zero_done:
    pop edx
    pop ecx
.ph_next:
    add ebx, edx
    dec ecx
    jmp .ph_loop

.ph_done:
    ; Build Multiboot1 info struct at 0x9000
    mov edi, 0x9000
    xor eax, eax
    mov ecx, 24
    rep stosd

    mov dword [0x9000], 0x01       ; flags: mem_lower / mem_upper
    mov dword [0x9000 + 4], 640    ; mem_lower = 640 KB
    mov dword [0x9000 + 8], 130048 ; mem_upper = ~127 MB fallback

    ; If E820 entries > 0, populate mmap_length and mmap_addr
    movzx eax, word [e820_count]
    test eax, eax
    jz .boot_kernel
    ; Convert 24-byte E820 entries at 0x5000 to 24-byte Multiboot mmap at 0x6000
    mov ecx, eax
    mov esi, 0x5000
    mov edi, 0x6000
.mmap_conv:
    mov dword [edi], 20            ; size = 20
    mov eax, [esi]
    mov [edi + 4], eax             ; base_addr_low
    mov eax, [esi + 4]
    mov [edi + 8], eax             ; base_addr_high
    mov eax, [esi + 8]
    mov [edi + 12], eax            ; length_low
    mov eax, [esi + 12]
    mov [edi + 16], eax            ; length_high
    mov eax, [esi + 16]
    mov [edi + 20], eax            ; type
    add esi, 24
    add edi, 24
    loop .mmap_conv

    movzx eax, word [e820_count]
    imul eax, 24
    or dword [0x9000], 0x40        ; flags |= MULTIBOOT_INFO_MEM_MAP
    mov dword [0x9000 + 44], eax   ; mmap_length
    mov dword [0x9000 + 48], 0x6000 ; mmap_addr

.boot_kernel:
    mov eax, 0x2BADB002
    mov ebx, 0x9000
    mov ecx, [elf_entry]
    jmp ecx

; ---------------------------------------------------------------------------
; Data
; ---------------------------------------------------------------------------
boot_drive:  db 0
e820_count:  dw 0
kernel_lba:  dd 0
kernel_size: dd 0
elf_entry:   dd 0

dap:
    db 0x10, 0x00
dap_cnt:
    dw 0
dap_off:
    dw 0
dap_seg:
    dw 0
dap_lba_lo:
    dd 0
dap_lba_hi:
    dd 0

gdt_start:
    dq 0x0000000000000000
    dq 0x00CF9A000000FFFF          ; 0x08: 32-bit code
    dq 0x00CF92000000FFFF          ; 0x10: 32-bit data
gdt_end:

gdt_desc:
    dw gdt_end - gdt_start - 1
    dd gdt_start

msg_banner:
    db " _    ___   ____   _  _   ", 13, 10
    db "/ |  / _ \ |___ \ | || |  ", 13, 10
    db "| | | | | |  __) || || |_ ", 13, 10
    db "| | | |_| | / __/ |__   _|", 13, 10
    db "|_|  \___/ |_____|   |_|  ", 13, 10, 13, 10
    db "1024OS/x86 BIOS bootstrap", 13, 10
    db "Boot mode: BIOS", 13, 10, 0

msg_loading:     db "Loading /1024... ", 0
msg_bytes:       db " bytes", 13, 10, 0
msg_err_disk:    db "Error: disk read failed", 13, 10, 0
msg_err_nf:      db "Error: /1024 not found", 13, 10, 0
msg_countdown:   db "Hit [Enter] to boot, or any other key for prompt.", 13, 10, "Booting in ", 0
msg_dots:        db "... ", 0
msg_crlf:        db 13, 10, 0
msg_bs:          db 8, ' ', 8, 0
msg_shell_intro: db 13, 10, "Type 'help' for commands, 'boot' to start.", 13, 10, 0
msg_ok:          db "OK ", 0
msg_help:        db "Commands: boot, help, reboot", 13, 10, 0
msg_unknown:     db "Unknown command", 13, 10, 0
cmd_boot:        db "boot", 0
cmd_help:        db "help", 0
cmd_qmark:       db "?", 0
cmd_reboot:      db "reboot", 0
cmd_buf:         times 32 db 0

times 2048 - ($ - $$) db 0
