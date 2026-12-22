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

    ; Switch to a VBE linear 1920x1080 mode only after validating it.
    call setup_vbe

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
    cmp cx, 14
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
    mov si, cmd_buf
    mov di, cmd_resolution
    call strcmp_16
    je .do_resolution
    mov si, msg_unknown
    call puts
    jmp .shell_prompt
.do_help:
    mov si, msg_help
    call puts
    jmp .shell_prompt
.do_resolution:
    mov si, msg_resolutions
    call puts
.read_resolution:
    xor ah, ah
    int 0x16
    cmp al, '0'
    jb .read_resolution
    cmp al, '5'
    ja .read_resolution
    sub al, '0'
    mov [vbe_choice], al
    mov si, msg_crlf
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

setup_vbe:
    movzx bx, byte [vbe_choice]
    test bx, bx
    jnz .requested_mode
    mov bl, 5
    sub bl, [vbe_fallback]
    movzx bx, bl
.requested_mode:
    dec bx
    shl bx, 2
    mov ax, [resolution_table + bx]
    mov [vbe_req_width], ax
    mov ax, [resolution_table + bx + 2]
    mov [vbe_req_height], ax
.request_ready:
    mov byte [vbe_active], 0
    mov dword [0x7000], 0x32454256 ; "VBE2"
    xor ax, ax
    mov es, ax
    mov di, 0x7000
    mov ax, 0x4F00
    push ds
    push es
    int 0x10
    pop es
    pop ds
    cmp ax, 0x004F
    jne .done
    cmp dword [0x7000], 0x41534556 ; "VESA"
    jne .done
    cmp word [0x7004], 0x0200
    jb .done

    ; Normalize the controller's far pointer so the short scan cannot wrap.
    movzx eax, word [0x700E]
    movzx edx, word [0x7010]
    shl edx, 4
    add eax, edx
    test eax, eax
    jz .done
    mov edx, eax
    and ax, 0x000F
    shr edx, 4
    mov fs, dx
    mov si, ax
    mov bp, 256
.mode_loop:
    mov cx, [fs:si]
    add si, 2
    cmp cx, 0xFFFF
    je .done
    mov [vbe_mode], cx

    push fs
    push si
    push bp
    push ds
    push es
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ax, 0x4F01
    mov cx, [vbe_mode]
    mov di, 0x7200
    int 0x10
    pop es
    pop ds
    pop bp
    pop si
    pop fs
    cmp ax, 0x004F
    jne .next_mode

    mov ax, [0x7200]
    and ax, 0x0081
    cmp ax, 0x0081              ; supported + linear framebuffer
    jne .next_mode
    mov ax, [0x7212]
    cmp ax, [vbe_req_width]
    jne .next_mode
    mov ax, [0x7214]
    cmp ax, [vbe_req_height]
    jne .next_mode
    cmp byte [0x721B], 6        ; direct-color memory model
    jne .next_mode
    cmp byte [0x7219], 32
    je .check_pitch
    cmp byte [0x7219], 24
    jne .next_mode
.check_pitch:
    mov ax, [0x7210]            ; banked pitch, replaced by VBE3 linear pitch
    cmp word [0x7004], 0x0300
    jb .pitch_ready
    mov dx, [0x7232]
    test dx, dx
    jz .pitch_ready
    mov ax, dx
.pitch_ready:
    mov [vbe_pitch], ax
    movzx eax, byte [0x7219]
    shr eax, 3
    imul eax, eax, 1920
    cmp ax, [vbe_pitch]
    ja .next_mode
    mov dx, [vbe_pitch]
    sub dx, ax
    cmp dx, 4096
    ja .next_mode
    mov eax, [0x7228]            ; 32-bit physical framebuffer base
    test eax, eax
    jz .next_mode
    mov [vbe_address], eax

    ; Prefer the VBE3 linear color masks when firmware supplies them.
    mov bx, 31
    cmp word [0x7004], 0x0300
    jb .masks_ready
    cmp byte [0x7236], 0
    je .masks_ready
    mov bx, 54
.masks_ready:
    mov [vbe_mask_base], bx
    mov di, 0x7200
    add di, bx
    mov cx, 3
.check_masks:
    movzx ax, byte [di]
    test ax, ax
    jz .next_mode
    movzx dx, byte [di + 1]
    add ax, dx
    movzx dx, byte [0x7219]
    cmp ax, dx
    ja .next_mode
    add di, 2
    loop .check_masks

    mov bx, [vbe_mask_base]
    add bx, 0x7200
    mov al, [bx]
    mov [vbe_red_size], al
    mov al, [bx + 1]
    mov [vbe_red_pos], al
    mov al, [bx + 2]
    mov [vbe_green_size], al
    mov al, [bx + 3]
    mov [vbe_green_pos], al
    mov al, [bx + 4]
    mov [vbe_blue_size], al
    mov al, [bx + 5]
    mov [vbe_blue_pos], al
    mov ax, [0x7212]
    mov [vbe_width], ax
    mov ax, [0x7214]
    mov [vbe_height], ax
    mov al, [0x7219]
    mov [vbe_bpp], al

    mov bx, [vbe_mode]
    or bx, 0x4000              ; request the linear framebuffer
    mov ax, 0x4F02
    push ds
    push es
    int 0x10
    pop es
    pop ds
    cmp ax, 0x004F
    jne .set_failed
    mov byte [vbe_active], 1
    ret

.set_failed:
    mov ax, 0x0003              ; restore a known text mode on failure
    int 0x10
.done:
    cmp byte [vbe_choice], 0
    je .auto_fallback
    mov byte [vbe_choice], 0
    mov byte [vbe_fallback], 0
    jmp setup_vbe
.auto_fallback:
    cmp byte [vbe_fallback], 4
    jae .done_ret
    inc byte [vbe_fallback]
    jmp setup_vbe
.done_ret:
    ret

.next_mode:
    dec bp
    jnz .mode_loop
    jmp .done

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

    cmp byte [vbe_active], 1
    jne .no_framebuffer
    or dword [0x9000], 0x1000     ; MULTIBOOT_INFO_FRAMEBUFFER_INFO
    mov eax, [vbe_address]
    mov [0x9000 + 88], eax
    mov dword [0x9000 + 92], 0
    movzx eax, word [vbe_pitch]
    mov [0x9000 + 96], eax
    movzx eax, word [vbe_width]
    mov [0x9000 + 100], eax
    movzx eax, word [vbe_height]
    mov [0x9000 + 104], eax
    mov al, [vbe_bpp]
    mov [0x9000 + 108], al
    mov byte [0x9000 + 109], 1  ; RGB framebuffer
    mov al, [vbe_red_pos]
    mov [0x9000 + 110], al
    mov al, [vbe_red_size]
    mov [0x9000 + 111], al
    mov al, [vbe_green_pos]
    mov [0x9000 + 112], al
    mov al, [vbe_green_size]
    mov [0x9000 + 113], al
    mov al, [vbe_blue_pos]
    mov [0x9000 + 114], al
    mov al, [vbe_blue_size]
    mov [0x9000 + 115], al
.no_framebuffer:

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
vbe_choice: db 0
vbe_fallback: db 0
e820_count:  dw 0
kernel_lba:  dd 0
kernel_size: dd 0
elf_entry:   dd 0
vbe_active:  db 0
vbe_mode:    dw 0
vbe_pitch:   dw 0
vbe_width:   dw 0
vbe_height:  dw 0
vbe_req_width: dw 0
vbe_req_height: dw 0
vbe_bpp:     db 0
vbe_mask_base: dw 0
vbe_address: dd 0
vbe_red_pos: db 0
vbe_red_size: db 0
vbe_green_pos: db 0
vbe_green_size: db 0
vbe_blue_pos: db 0
vbe_blue_size: db 0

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
    db "1024OS BIOS", 13, 10
    db "Boot mode: BIOS", 13, 10, 0

msg_err_disk:    db "Disk read error", 13, 10, 0
msg_err_nf:      db "/1024 not found", 13, 10, 0
msg_countdown:   db "Enter=boot; other key=prompt. In ", 0
msg_dots:        db "... ", 0
msg_crlf:        db 13, 10, 0
msg_bs:          db 8, ' ', 8, 0
msg_shell_intro: db 13, 10, "Type help", 13, 10, 0
msg_ok:          db "OK ", 0
msg_help:        db "boot, resolution, help, reboot", 13, 10, 0
msg_unknown:     db "?", 13, 10, 0
cmd_boot:        db "boot", 0
cmd_help:        db "help", 0
cmd_qmark:       db "?", 0
cmd_reboot:      db "reboot", 0
cmd_resolution:  db "resolution", 0
cmd_buf:         times 16 db 0
msg_resolutions: db "1:640x480 2:800x600 3:1024x768 4:1280x720 5:1920x1080 0:auto", 13, 10, 0
resolution_table:
    dw 640, 480, 800, 600, 1024, 768, 1280, 720, 1920, 1080

times 2048 - ($ - $$) db 0
