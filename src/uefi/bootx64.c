#include "efi.h"

#define MULTIBOOT_BOOTLOADER_MAGIC 0x2BADB002u
#define MULTIBOOT_INFO_MEMORY_MAP (1u << 6)
#define MULTIBOOT_INFO_FRAMEBUFFER_INFO (1u << 12)

#define ELF_MAGIC 0x464C457Fu
#define PT_LOAD 1u

#define SERIAL_COM1 0x3F8u

#define MAX_MMAP_ENTRIES 256u
#define BOOT_INFO_MAX_ADDR 0x00FFFFFFULL
#define TRAMPOLINE_MAX_ADDR 0x00FFFFFFULL

typedef struct __attribute__((packed)) {
    UINT32 flags;
    UINT32 mem_lower;
    UINT32 mem_upper;
    UINT32 boot_device;
    UINT32 cmdline;
    UINT32 mods_count;
    UINT32 mods_addr;
    UINT32 syms[4];
    UINT32 mmap_length;
    UINT32 mmap_addr;
    UINT32 drives_length;
    UINT32 drives_addr;
    UINT32 config_table;
    UINT32 boot_loader_name;
    UINT32 apm_table;
    UINT32 vbe_control_info;
    UINT32 vbe_mode_info;
    UINT16 vbe_mode;
    UINT16 vbe_interface_seg;
    UINT16 vbe_interface_off;
    UINT16 vbe_interface_len;
    UINT64 framebuffer_addr;
    UINT32 framebuffer_pitch;
    UINT32 framebuffer_width;
    UINT32 framebuffer_height;
    UINT8 framebuffer_bpp;
    UINT8 framebuffer_type;
    UINT8 framebuffer_red_pos;
    UINT8 framebuffer_red_size;
    UINT8 framebuffer_green_pos;
    UINT8 framebuffer_green_size;
    UINT8 framebuffer_blue_pos;
    UINT8 framebuffer_blue_size;
} MultibootInfo;

typedef struct __attribute__((packed)) {
    UINT32 size;
    UINT64 base_addr;
    UINT64 length;
    UINT32 type;
} MultibootMmapEntry;

typedef struct __attribute__((packed)) {
    UINT32 e_ident_magic;
    UINT8 e_ident_class;
    UINT8 e_ident_data;
    UINT8 e_ident_version;
    UINT8 e_ident_osabi;
    UINT8 e_ident_pad[8];
    UINT16 e_type;
    UINT16 e_machine;
    UINT32 e_version;
    UINT32 e_entry;
    UINT32 e_phoff;
    UINT32 e_shoff;
    UINT32 e_flags;
    UINT16 e_ehsize;
    UINT16 e_phentsize;
    UINT16 e_phnum;
    UINT16 e_shentsize;
    UINT16 e_shnum;
    UINT16 e_shstrndx;
} Elf32Ehdr;

typedef struct __attribute__((packed)) {
    UINT32 p_type;
    UINT32 p_offset;
    UINT32 p_vaddr;
    UINT32 p_paddr;
    UINT32 p_filesz;
    UINT32 p_memsz;
    UINT32 p_flags;
    UINT32 p_align;
} Elf32Phdr;

extern UINT8 uefi_trampoline_start[];
extern UINT8 uefi_trampoline_end[];

static const EFI_GUID g_loaded_image_guid = {
    0x5B1B31A1u, 0x9562u, 0x11D2u, {0x8Eu, 0x3Fu, 0x00u, 0xA0u, 0xC9u, 0x69u, 0x72u, 0x3Bu}};
static const EFI_GUID g_simple_fs_guid = {
    0x964E5B22u, 0x6459u, 0x11D2u, {0x8Eu, 0x39u, 0x00u, 0xA0u, 0xC9u, 0x69u, 0x72u, 0x3Bu}};
static const EFI_GUID g_file_info_guid = {
    0x09576E92u, 0x6D3Fu, 0x11D2u, {0x8Eu, 0x39u, 0x00u, 0xA0u, 0xC9u, 0x69u, 0x72u, 0x3Bu}};
static const EFI_GUID g_gop_guid = {
    0x9042A9DEu, 0x23DCu, 0x4A38u, {0x96u, 0xFBu, 0x7Au, 0xDEu, 0xD0u, 0x80u, 0x51u, 0x6Au}};

static UINT32 g_requested_width;
static UINT32 g_requested_height;

static inline void outb(UINT16 port, UINT8 val) {
    asm volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline UINT8 inb(UINT16 port) {
    UINT8 ret;
    asm volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static void serial_putc(char c) {
    UINT32 timeout = 100000u;
    while (!(inb((UINT16)(SERIAL_COM1 + 5u)) & 0x20u) && timeout) timeout--;
    if (timeout) outb((UINT16)SERIAL_COM1, (UINT8)c);
}

static void serial_puts(const char *s) {
    while (*s) serial_putc(*s++);
}

static void serial_hex64(UINT64 v) {
    static const char digits[] = "0123456789ABCDEF";
    serial_puts("0x");
    for (int shift = 60; shift >= 0; shift -= 4) {
        serial_putc(digits[(v >> shift) & 0xFu]);
    }
}

static void con_puts(EFI_SYSTEM_TABLE *st, const CHAR16 *s) {
    if (st && st->ConOut && st->ConOut->OutputString) {
        st->ConOut->OutputString(st->ConOut, s);
    }
}

static void con_put_dec(EFI_SYSTEM_TABLE *st, UINTN val) {
    CHAR16 buf[24];
    int i = 0;
    if (val == 0) {
        con_puts(st, u"0");
        return;
    }
    while (val > 0 && i < 23) {
        buf[i++] = (CHAR16)(u'0' + (val % 10));
        val /= 10;
    }
    CHAR16 out[24];
    int j = 0;
    while (i > 0) {
        out[j++] = buf[--i];
    }
    out[j] = 0;
    con_puts(st, out);
}

static int uefi_streq(const CHAR16 *a, const CHAR16 *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

typedef struct {
    UINT16 ScanCode;
    CHAR16 UnicodeChar;
} UefiInputKey;

static void uefi_select_resolution(EFI_SYSTEM_TABLE *st, EFI_BOOT_SERVICES *bs,
                                   UefiInputKey *key);

typedef struct UefiTextIn {
    void *Reset;
    EFI_STATUS(__attribute__((ms_abi)) * ReadKeyStroke)(struct UefiTextIn *This, UefiInputKey *Key);
    void *WaitForKey;
} UefiTextIn;

static void uefi_select_resolution(EFI_SYSTEM_TABLE *st, EFI_BOOT_SERVICES *bs,
                                   UefiInputKey *key) {
    UefiTextIn *con_in = st ? (UefiTextIn *)st->ConIn : NULL;
    if (!con_in || !con_in->ReadKeyStroke) return;
    con_puts(st, u"Select resolution: 1=640x480 2=800x600 3=1024x768 4=1280x720 5=1920x1080 0=auto\r\n");
    for (;;) {
        while (con_in->ReadKeyStroke(con_in, key) != EFI_SUCCESS) {
            if (bs && bs->Stall) bs->Stall(10000);
        }
        switch (key->UnicodeChar) {
            case u'0':
                g_requested_width = g_requested_height = 0;
                con_puts(st, u"Using automatic resolution\r\n");
                return;
            case u'1':
                g_requested_width = 640;
                g_requested_height = 480;
                break;
            case u'2':
                g_requested_width = 800;
                g_requested_height = 600;
                break;
            case u'3':
                g_requested_width = 1024;
                g_requested_height = 768;
                break;
            case u'4':
                g_requested_width = 1280;
                g_requested_height = 720;
                break;
            case u'5':
                g_requested_width = 1920;
                g_requested_height = 1080;
                break;
            default:
                con_puts(st, u"Choose 0-5: ");
                continue;
        }
        con_puts(st, u"Requested ");
        con_put_dec(st, g_requested_width);
        con_puts(st, u"x");
        con_put_dec(st, g_requested_height);
        con_puts(st, u"; unavailable modes use automatic resolution\r\n");
        return;
    }
}

static void uefi_boot_countdown(EFI_SYSTEM_TABLE *st, EFI_BOOT_SERVICES *bs) {
    UefiTextIn *con_in = st ? (UefiTextIn *)st->ConIn : NULL;
    if (!st || !con_in || !con_in->ReadKeyStroke || !bs || !bs->Stall) {
        return;
    }
    con_puts(st, u"Hit [Enter] to boot, or any other key for prompt.\r\nBooting in ");
    UefiInputKey key;
    for (int sec = 5; sec >= 1; sec--) {
        CHAR16 d[2] = {(CHAR16)(u'0' + sec), 0};
        con_puts(st, d);
        con_puts(st, u"... ");
        for (int t = 0; t < 10; t++) {
            if (con_in->ReadKeyStroke(con_in, &key) == EFI_SUCCESS) {
                if (key.UnicodeChar == u'\r' || key.UnicodeChar == u'\n') {
                    con_puts(st, u"\r\n");
                    return;
                }
                con_puts(st, u"\r\n\r\nType 'help' for commands, 'boot' to start.\r\n");
                CHAR16 cmd[32];
                for (;;) {
                    con_puts(st, u"OK ");
                    int len = 0;
                    for (;;) {
                        while (con_in->ReadKeyStroke(con_in, &key) != EFI_SUCCESS) {
                            bs->Stall(10000);
                        }
                        if (key.UnicodeChar == u'\r' || key.UnicodeChar == u'\n') {
                            con_puts(st, u"\r\n");
                            cmd[len] = 0;
                            break;
                        } else if (key.UnicodeChar == 8) {
                            if (len > 0) {
                                len--;
                                con_puts(st, u"\b \b");
                            }
                        } else if (key.UnicodeChar >= 32 && len < 30) {
                            cmd[len++] = key.UnicodeChar;
                            CHAR16 ch[2] = {key.UnicodeChar, 0};
                            con_puts(st, ch);
                        }
                    }
                    if (len == 0) continue;
                    if (uefi_streq(cmd, u"boot")) return;
                    if (uefi_streq(cmd, u"resolution")) {
                        uefi_select_resolution(st, bs, &key);
                        continue;
                    }
                    if (uefi_streq(cmd, u"help") || uefi_streq(cmd, u"?")) {
                        con_puts(st, u"Commands: boot, resolution, help, reboot\r\n");
                    } else if (uefi_streq(cmd, u"reboot")) {
                        outb(0x64, 0xFE);
                        for (;;) asm volatile("hlt");
                    } else {
                        con_puts(st, u"Unknown command\r\n");
                    }
                }
            }
            bs->Stall(100000);
        }
    }
    con_puts(st, u"\r\n");
}

static void mem_copy(void *dst, const void *src, UINTN len) {
    volatile UINT8 *d = (volatile UINT8 *)dst;
    const volatile UINT8 *s = (const volatile UINT8 *)src;
    for (UINTN i = 0; i < len; i++) d[i] = s[i];
}

static void mem_zero(void *dst, UINTN len) {
    volatile UINT8 *d = (volatile UINT8 *)dst;
    for (UINTN i = 0; i < len; i++) d[i] = 0;
}

static void mask_to_pos_size(UINT32 mask, UINT8 *pos, UINT8 *size) {
    if (mask == 0) {
        *pos = 0;
        *size = 0;
        return;
    }
    UINT8 p = 0;
    while ((mask & 1u) == 0u && p < 32u) {
        mask >>= 1;
        p++;
    }
    UINT8 s = 0;
    while ((mask & 1u) != 0u && s < 32u) {
        mask >>= 1;
        s++;
    }
    *pos = p;
    *size = s;
}

static int setup_gop(EFI_BOOT_SERVICES *bs, MultibootInfo *mbi, UINT32 requested_width,
                     UINT32 requested_height) {
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop = NULL;
    EFI_STATUS status = bs->LocateProtocol(&g_gop_guid, NULL, (void **)&gop);
    if (EFI_ERROR(status) || !gop || !gop->Mode || !gop->Mode->Info) {
        serial_puts("[uefi] GOP not found\n");
        return 0;
    }

    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = gop->Mode->Info;
    UINT32 chosen_mode = gop->Mode->Mode;
    UINT32 best_score = 0;
    int found = 0;
    int selected_found = 0;
    for (UINT32 m = 0; m < gop->Mode->MaxMode; m++) {
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *mi = NULL;
        UINTN mi_size = 0;
        if (EFI_ERROR(gop->QueryMode(gop, m, &mi_size, &mi)) || !mi) continue;
        if (mi->PixelFormat > PixelBitMask || mi->HorizontalResolution < 640u ||
            mi->VerticalResolution < 480u || mi->HorizontalResolution > 1920u ||
            mi->VerticalResolution > 1080u ||
            mi->PixelsPerScanLine < mi->HorizontalResolution ||
            mi->PixelsPerScanLine > mi->HorizontalResolution + 1024u) {
            bs->FreePool(mi);
            continue;
        }

        if (requested_width && mi->HorizontalResolution == requested_width &&
            mi->VerticalResolution == requested_height) {
            chosen_mode = m;
            selected_found = 1;
        } else if (!requested_width && !selected_found) {
            UINT32 score = mi->HorizontalResolution * mi->VerticalResolution;
            if (mi->HorizontalResolution == 1920u && mi->VerticalResolution == 1080u)
                score += 1u;
            if (score > best_score) {
                best_score = score;
                chosen_mode = m;
                found = 1;
            }
        }
        bs->FreePool(mi);
    }
    if (selected_found) found = 1;
    if (!found && requested_width) {
        return setup_gop(bs, mbi, 0, 0);
    }
    if (found && chosen_mode != gop->Mode->Mode) {
        status = gop->SetMode(gop, chosen_mode);
        info = gop->Mode->Info;
        if (EFI_ERROR(status)) {
            serial_puts("[uefi] GOP mode switch failed; keeping current mode\n");
            if (requested_width) return setup_gop(bs, mbi, 0, 0);
        }
    }

    if (info->PixelFormat == PixelBltOnly || gop->Mode->FrameBufferBase == 0) {
        serial_puts("[uefi] GOP mode has no linear framebuffer\n");
        return 0;
    }

    UINT8 rpos = 0, rsize = 0, gpos = 0, gsize = 0, bpos = 0, bsize = 0;
    if (info->PixelFormat == PixelRedGreenBlueReserved8BitPerColor) {
        rpos = 0;
        rsize = 8;
        gpos = 8;
        gsize = 8;
        bpos = 16;
        bsize = 8;
    } else if (info->PixelFormat == PixelBlueGreenRedReserved8BitPerColor) {
        bpos = 0;
        bsize = 8;
        gpos = 8;
        gsize = 8;
        rpos = 16;
        rsize = 8;
    } else if (info->PixelFormat == PixelBitMask) {
        mask_to_pos_size(info->PixelInformation.RedMask, &rpos, &rsize);
        mask_to_pos_size(info->PixelInformation.GreenMask, &gpos, &gsize);
        mask_to_pos_size(info->PixelInformation.BlueMask, &bpos, &bsize);
    } else {
        return 0;
    }

    mbi->framebuffer_addr = gop->Mode->FrameBufferBase;
    mbi->framebuffer_pitch = info->PixelsPerScanLine * 4u;
    mbi->framebuffer_width = info->HorizontalResolution;
    mbi->framebuffer_height = info->VerticalResolution;
    mbi->framebuffer_bpp = 32;
    mbi->framebuffer_type = 1; /* MULTIBOOT_FRAMEBUFFER_TYPE_RGB */
    mbi->framebuffer_red_pos = rpos;
    mbi->framebuffer_red_size = rsize;
    mbi->framebuffer_green_pos = gpos;
    mbi->framebuffer_green_size = gsize;
    mbi->framebuffer_blue_pos = bpos;
    mbi->framebuffer_blue_size = bsize;
    mbi->flags |= MULTIBOOT_INFO_FRAMEBUFFER_INFO;

    serial_puts("[uefi] GOP fb=");
    serial_hex64(mbi->framebuffer_addr);
    serial_puts("\n");
    return 1;
}

static EFI_STATUS read_kernel_file(EFI_HANDLE image_handle, EFI_BOOT_SERVICES *bs, UINT8 **out_buf,
                                   UINTN *out_size) {
    EFI_LOADED_IMAGE_PROTOCOL *loaded = NULL;
    EFI_STATUS status = bs->HandleProtocol(image_handle, &g_loaded_image_guid, (void **)&loaded);
    if (EFI_ERROR(status) || !loaded) return status;

    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;
    status = bs->HandleProtocol(loaded->DeviceHandle, &g_simple_fs_guid, (void **)&fs);
    if (EFI_ERROR(status) || !fs) return status;

    EFI_FILE_PROTOCOL *root = NULL;
    status = fs->OpenVolume(fs, &root);
    if (EFI_ERROR(status) || !root) return status;

    static const CHAR16 path1[] = u"\\1024";
    static const CHAR16 path2[] = u"\\EFI\\BOOT\\1024";
    EFI_FILE_PROTOCOL *file = NULL;
    status = root->Open(root, &file, path1, EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(status) || !file) {
        status = root->Open(root, &file, path2, EFI_FILE_MODE_READ, 0);
    }
    if (EFI_ERROR(status) || !file) {
        root->Close(root);
        return status;
    }

    UINT8 info_buf[256];
    UINTN info_size = sizeof(info_buf);
    status = file->GetInfo(file, &g_file_info_guid, &info_size, info_buf);
    if (EFI_ERROR(status)) {
        file->Close(file);
        root->Close(root);
        return status;
    }

    EFI_FILE_INFO *finfo = (EFI_FILE_INFO *)info_buf;
    UINTN file_size = (UINTN)finfo->FileSize;
    UINTN pages = (file_size + 4095u) / 4096u;
    EFI_PHYSICAL_ADDRESS file_addr = 0;
    status = bs->AllocatePages(EFI_ALLOCATE_ANY_PAGES, EfiLoaderData, pages, &file_addr);
    if (EFI_ERROR(status)) {
        file->Close(file);
        root->Close(root);
        return status;
    }

    UINTN read_size = file_size;
    status = file->Read(file, &read_size, (void *)(UINTN)file_addr);
    file->Close(file);
    root->Close(root);
    if (EFI_ERROR(status) || read_size != file_size) {
        bs->FreePages(file_addr, pages);
        return EFI_ERROR(status) ? status : EFI_INVALID_PARAMETER;
    }

    *out_buf = (UINT8 *)(UINTN)file_addr;
    *out_size = file_size;
    return EFI_SUCCESS;
}

static int parse_elf32_bounds(const UINT8 *buf, UINTN size, UINT32 *entry_out, UINT64 *min_out,
                              UINT64 *max_out) {
    if (size < sizeof(Elf32Ehdr)) return 0;
    const Elf32Ehdr *eh = (const Elf32Ehdr *)buf;
    if (eh->e_ident_magic != ELF_MAGIC) return 0;
    if (eh->e_ident_class != 1 || eh->e_ident_data != 1) return 0;
    if (eh->e_machine != 3) return 0; /* EM_386 */
    if (eh->e_phoff + (UINTN)eh->e_phnum * eh->e_phentsize > size) return 0;

    UINT64 kmin = ~0ULL;
    UINT64 kmax = 0;
    int any = 0;
    for (UINT16 i = 0; i < eh->e_phnum; i++) {
        const Elf32Phdr *ph = (const Elf32Phdr *)(buf + eh->e_phoff + (UINTN)i * eh->e_phentsize);
        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) continue;
        if ((UINTN)ph->p_offset + (UINTN)ph->p_filesz > size) return 0;
        UINT64 start = (UINT64)ph->p_paddr;
        UINT64 end = start + (UINT64)ph->p_memsz;
        if (start < kmin) kmin = start;
        if (end > kmax) kmax = end;
        any = 1;
    }
    if (!any) return 0;

    *entry_out = eh->e_entry;
    *min_out = kmin;
    *max_out = kmax;
    return 1;
}

static void load_elf32_segments(const UINT8 *buf) {
    const Elf32Ehdr *eh = (const Elf32Ehdr *)buf;
    for (UINT16 i = 0; i < eh->e_phnum; i++) {
        const Elf32Phdr *ph = (const Elf32Phdr *)(buf + eh->e_phoff + (UINTN)i * eh->e_phentsize);
        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) continue;
        UINT8 *dst = (UINT8 *)(UINTN)ph->p_paddr;
        if (ph->p_filesz > 0) {
            mem_copy(dst, buf + ph->p_offset, ph->p_filesz);
        }
        if (ph->p_memsz > ph->p_filesz) {
            mem_zero(dst + ph->p_filesz, ph->p_memsz - ph->p_filesz);
        }
    }
}

static int uefi_mem_is_usable(UINT32 type) {
    return (type == EfiConventionalMemory || type == EfiLoaderCode || type == EfiLoaderData ||
            type == EfiBootServicesCode || type == EfiBootServicesData);
}

static void append_mmap_entry(MultibootMmapEntry *out, UINT32 *count, UINT64 base, UINT64 len,
                              UINT32 type) {
    if (len == 0) return;
    if (*count > 0) {
        MultibootMmapEntry *prev = &out[*count - 1];
        if (prev->type == type && prev->base_addr + prev->length == base) {
            prev->length += len;
            return;
        }
    }
    if (*count >= MAX_MMAP_ENTRIES) return;
    out[*count].size = 20u;
    out[*count].base_addr = base;
    out[*count].length = len;
    out[*count].type = type;
    (*count)++;
}

static void add_range_excluding(MultibootMmapEntry *out, UINT32 *count, UINT64 base, UINT64 len,
                                UINT32 type, UINT64 res_start, UINT64 res_end) {
    UINT64 end = base + len;
    if (type != 1u || end <= res_start || base >= res_end) {
        append_mmap_entry(out, count, base, len, type);
        return;
    }
    if (base < res_start) {
        append_mmap_entry(out, count, base, res_start - base, 1u);
    }
    UINT64 ov_start = base > res_start ? base : res_start;
    UINT64 ov_end = end < res_end ? end : res_end;
    append_mmap_entry(out, count, ov_start, ov_end - ov_start, 2u);
    if (end > res_end) {
        append_mmap_entry(out, count, res_end, end - res_end, 1u);
    }
}

static void build_multiboot_mmap(MultibootInfo *mbi, MultibootMmapEntry *out, const UINT8 *efi_map,
                                 UINTN map_size, UINTN desc_size, UINT64 res_start,
                                 UINT64 res_end) {
    UINT32 count = 0;
    for (UINTN off = 0; off + desc_size <= map_size; off += desc_size) {
        const EFI_MEMORY_DESCRIPTOR *d = (const EFI_MEMORY_DESCRIPTOR *)(efi_map + off);
        UINT64 base = d->PhysicalStart;
        UINT64 len = d->NumberOfPages * 4096ULL;
        UINT32 type = uefi_mem_is_usable(d->Type) ? 1u : 2u;
        add_range_excluding(out, &count, base, len, type, res_start, res_end);
    }
    mbi->mmap_addr = (UINT32)(UINTN)out;
    mbi->mmap_length = count * (UINT32)sizeof(MultibootMmapEntry);
    mbi->flags |= MULTIBOOT_INFO_MEMORY_MAP;
}

static int ranges_overlap(UINT64 a0, UINT64 a1, UINT64 b0, UINT64 b1) {
    return a0 < b1 && b0 < a1;
}

static EFI_STATUS alloc_safe_low_pages(EFI_BOOT_SERVICES *bs, UINTN pages, UINT64 avoid_start,
                                       UINT64 avoid_end, EFI_PHYSICAL_ADDRESS *out_addr) {
    UINT64 size = (UINT64)pages * 4096ULL;
    EFI_PHYSICAL_ADDRESS limit = BOOT_INFO_MAX_ADDR;
    for (int attempt = 0; attempt < 8; attempt++) {
        EFI_PHYSICAL_ADDRESS addr = limit;
        EFI_STATUS status =
            bs->AllocatePages(EFI_ALLOCATE_MAX_ADDRESS, EfiLoaderData, pages, &addr);
        if (EFI_ERROR(status)) return status;
        if (!ranges_overlap(addr, addr + size, avoid_start, avoid_end)) {
            *out_addr = addr;
            return EFI_SUCCESS;
        }
        bs->FreePages(addr, pages);
        if (avoid_start <= size + 4096ULL) break;
        limit = avoid_start - 4096ULL;
    }
    return EFI_NOT_FOUND;
}

__attribute__((section(".text.efi_main"))) EFI_STATUS EFIAPI efi_main(EFI_HANDLE image_handle,
                                                                      EFI_SYSTEM_TABLE *st) {
    EFI_BOOT_SERVICES *bs = st->BootServices;
    bs->SetWatchdogTimer(0, 0, 0, NULL);

    con_puts(st, u" _    ___   ____   _  _   \r\n");
    con_puts(st, u"/ |  / _ \\ |___ \\ | || |  \r\n");
    con_puts(st, u"| | | | | |  __) || || |_ \r\n");
    con_puts(st, u"| | | |_| | / __/ |__   _|\r\n");
    con_puts(st, u"|_|  \\___/ |_____|   |_|  \r\n\r\n");
    con_puts(st, u"1024OS/x86_64 EFI bootstrap\r\n");
    con_puts(st, u"Boot mode: UEFI\r\n");
    uefi_boot_countdown(st, bs);
    serial_puts("[uefi] 1024OS UEFI bootloader starting\n");

    UINT8 *kernel_buf = NULL;
    UINTN kernel_size = 0;
    EFI_STATUS status = read_kernel_file(image_handle, bs, &kernel_buf, &kernel_size);
    if (EFI_ERROR(status)) {
        con_puts(st, u"Error: failed to read \\1024\r\n");
        serial_puts("[uefi] failed to read kernel file\n");
        for (;;) asm volatile("hlt");
    }
    con_puts(st, u"Loading /1024... ");
    con_put_dec(st, kernel_size);
    con_puts(st, u" bytes\r\n");
    serial_puts("[uefi] kernel loaded into temp buffer\n");

    UINT32 entry_addr = 0;
    UINT64 kmin = 0, kmax = 0;
    if (!parse_elf32_bounds(kernel_buf, kernel_size, &entry_addr, &kmin, &kmax)) {
        con_puts(st, u"Error: invalid ELF32 kernel\r\n");
        serial_puts("[uefi] invalid ELF32 kernel\n");
        for (;;) asm volatile("hlt");
    }
    serial_puts("[uefi] ELF32 entry=");
    serial_hex64(entry_addr);
    serial_puts(" kmin=");
    serial_hex64(kmin);
    serial_puts(" kmax=");
    serial_hex64(kmax);
    serial_puts("\n");

    /* Allocate MultibootInfo + mmap buffer (4 pages = 16 KiB) safely below 16 MiB */
    EFI_PHYSICAL_ADDRESS boot_info_addr = 0;
    UINTN boot_info_pages = 4;
    status = alloc_safe_low_pages(bs, boot_info_pages, kmin, kmax, &boot_info_addr);
    if (EFI_ERROR(status)) {
        con_puts(st, u"Error: out of memory for MultibootInfo\r\n");
        serial_puts("[uefi] failed to alloc boot_info\n");
        for (;;) asm volatile("hlt");
    }
    MultibootInfo *mbi = (MultibootInfo *)(UINTN)boot_info_addr;
    mem_zero(mbi, boot_info_pages * 4096u);
    MultibootMmapEntry *mb_mmap = (MultibootMmapEntry *)((UINT8 *)mbi + 256u);

    /* Allocate 64->32 trampoline page safely below 16 MiB */
    EFI_PHYSICAL_ADDRESS tramp_addr = 0;
    status = alloc_safe_low_pages(bs, 1, kmin, kmax, &tramp_addr);
    if (EFI_ERROR(status)) {
        con_puts(st, u"Error: out of memory for trampoline\r\n");
        serial_puts("[uefi] failed to alloc trampoline\n");
        for (;;) asm volatile("hlt");
    }
    UINTN tramp_size = (UINTN)(uefi_trampoline_end - uefi_trampoline_start);
    mem_copy((void *)(UINTN)tramp_addr, uefi_trampoline_start, tramp_size);

    /* Setup GOP linear framebuffer */
    setup_gop(bs, mbi, g_requested_width, g_requested_height);

    /* Allocate UEFI memory map buffer */
    UINTN mmap_buf_size = 16384u;
    UINT8 *efi_mmap = NULL;
    status = bs->AllocatePool(EfiLoaderData, mmap_buf_size, (void **)&efi_mmap);
    if (EFI_ERROR(status) || !efi_mmap) {
        con_puts(st, u"Error: out of memory for UEFI memory map\r\n");
        serial_puts("[uefi] failed to alloc efi_mmap\n");
        for (;;) asm volatile("hlt");
    }

    UINTN map_size = 0;
    UINTN map_key = 0;
    UINTN desc_size = 0;
    UINT32 desc_version = 0;

    for (int retry = 0; retry < 8; retry++) {
        map_size = mmap_buf_size;
        status = bs->GetMemoryMap(&map_size, (EFI_MEMORY_DESCRIPTOR *)efi_mmap, &map_key,
                                  &desc_size, &desc_version);
        if (status == EFI_BUFFER_TOO_SMALL) {
            bs->FreePool(efi_mmap);
            mmap_buf_size = map_size + 4096u;
            status = bs->AllocatePool(EfiLoaderData, mmap_buf_size, (void **)&efi_mmap);
            if (EFI_ERROR(status) || !efi_mmap) {
                for (;;) asm volatile("hlt");
            }
            continue;
        }
        if (EFI_ERROR(status)) {
            serial_puts("[uefi] GetMemoryMap failed\n");
            for (;;) asm volatile("hlt");
        }
        status = bs->ExitBootServices(image_handle, map_key);
        if (!EFI_ERROR(status)) break;
    }
    if (EFI_ERROR(status)) {
        serial_puts("[uefi] ExitBootServices failed\n");
        for (;;) asm volatile("hlt");
    }

    asm volatile("cli");
    serial_puts("[uefi] ExitBootServices OK, jumping to 1024OS\n");

    /* Build Multiboot1 memory map, reserving our boot_info pages */
    build_multiboot_mmap(mbi, mb_mmap, efi_mmap, map_size, desc_size, boot_info_addr,
                         boot_info_addr + (UINT64)boot_info_pages * 4096ULL);

    /* Copy ELF32 kernel PT_LOAD segments into place */
    load_elf32_segments(kernel_buf);

    /* Jump to 64->32 trampoline (System V ABI: rdi=entry, rsi=mbi, rdx=tramp_base) */
    typedef void (*TrampolineFn)(UINT32 entry, UINT32 mbi_addr, UINT64 tramp_base)
        __attribute__((noreturn));
    TrampolineFn tramp = (TrampolineFn)(UINTN)tramp_addr;
    tramp(entry_addr, (UINT32)(UINTN)mbi, (UINT64)tramp_addr);
}
