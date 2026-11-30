#ifndef MEMORY_H
#define MEMORY_H

#define MULTIBOOT_BOOTLOADER_MAGIC 0x2BADB002
#define MULTIBOOT_INFO_MEMORY_MAP (1u << 6)
#define MAX_ADDRESSABLE_MEMORY (1ULL << 32)

typedef struct __attribute__((packed)) {
    unsigned int flags;
    unsigned int mem_lower;
    unsigned int mem_upper;
    unsigned int boot_device;
    unsigned int cmdline;
    unsigned int mods_count;
    unsigned int mods_addr;
    unsigned int symbols[4];
    unsigned int mmap_length;
    unsigned int mmap_addr;
} MultibootInfo;

typedef struct __attribute__((packed)) {
    unsigned int size;
    unsigned long long base_addr;
    unsigned long long length;
    unsigned int type;
} MultibootMemoryMapEntry;

static unsigned int usable_memory_mb;
static int usable_memory_available;

void memory_init(unsigned int magic, unsigned int info_address) {
    usable_memory_mb = 0;
    usable_memory_available = 0;

    if (magic != MULTIBOOT_BOOTLOADER_MAGIC || !info_address) return;

    const MultibootInfo *info = (const MultibootInfo *)info_address;
    if (!(info->flags & MULTIBOOT_INFO_MEMORY_MAP) || !info->mmap_length || !info->mmap_addr) return;

    unsigned long long map_start = info->mmap_addr;
    unsigned long long map_end = map_start + info->mmap_length;
    if (map_end > MAX_ADDRESSABLE_MEMORY) return;

    unsigned long long usable_bytes = 0;
    unsigned int offset = 0;
    unsigned int entries = 0;

    while (offset < info->mmap_length) {
        unsigned int remaining = info->mmap_length - offset;
        const MultibootMemoryMapEntry *entry =
            (const MultibootMemoryMapEntry *)(info->mmap_addr + offset);
        if (remaining < sizeof(entry->size) || entry->size < 20 ||
            entry->size > remaining - sizeof(entry->size)) {
            return;
        }

        entries++;
        if (entry->type == 1 && entry->length && entry->base_addr < MAX_ADDRESSABLE_MEMORY) {
            unsigned long long length = entry->length;
            if (length > MAX_ADDRESSABLE_MEMORY - entry->base_addr) {
                length = MAX_ADDRESSABLE_MEMORY - entry->base_addr;
            }
            usable_bytes += length;
        }

        offset += sizeof(entry->size) + entry->size;
    }

    if (!entries) return;
    usable_memory_mb = (unsigned int)(usable_bytes / (1024ULL * 1024ULL));
    usable_memory_available = 1;
}

int has_usable_memory_info(void) {
    return usable_memory_available;
}

unsigned int get_usable_ram_mb(void) {
    return usable_memory_mb;
}

#endif
