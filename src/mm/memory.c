#include <drivers/fb.h>
#include <mm/memory.h>

#define MULTIBOOT_BOOTLOADER_MAGIC 0x2BADB002
#define MULTIBOOT_INFO_MEMORY_MAP (1u << 6)
#define MULTIBOOT_INFO_FRAMEBUFFER_INFO (1u << 12)
#define MAX_ADDRESSABLE_MEMORY (1ULL << 32)
#define PAGE_SIZE 4096u
#define FRAME_COUNT 1048576u
#define FRAME_STATE_BYTES (FRAME_COUNT / 4u)

#define FRAME_RESERVED 0u
#define FRAME_FREE 1u
#define FRAME_ALLOCATED 2u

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
    unsigned int drives_length;
    unsigned int drives_addr;
    unsigned int config_table;
    unsigned int boot_loader_name;
    unsigned int apm_table;
    unsigned int vbe_control_info;
    unsigned int vbe_mode_info;
    unsigned short vbe_mode;
    unsigned short vbe_interface_seg;
    unsigned short vbe_interface_off;
    unsigned short vbe_interface_len;
    unsigned long long framebuffer_addr;
    unsigned int framebuffer_pitch;
    unsigned int framebuffer_width;
    unsigned int framebuffer_height;
    unsigned char framebuffer_bpp;
    unsigned char framebuffer_type;
    unsigned char framebuffer_red_pos;
    unsigned char framebuffer_red_size;
    unsigned char framebuffer_green_pos;
    unsigned char framebuffer_green_size;
    unsigned char framebuffer_blue_pos;
    unsigned char framebuffer_blue_size;
} MultibootInfo;

typedef struct __attribute__((packed)) {
    unsigned int size;
    unsigned long long base_addr;
    unsigned long long length;
    unsigned int type;
} MultibootMemoryMapEntry;

static unsigned int usable_memory_mb;
static unsigned long long usable_memory_bytes;
static int usable_memory_available;
static unsigned char frame_states[FRAME_STATE_BYTES];
static unsigned int free_frame_count;
static int frame_allocator_ready;

extern unsigned char kernel_end asm("kernel_end");

static unsigned char get_frame_state(unsigned int frame) {
    unsigned int shift = (frame & 3u) * 2u;
    return (frame_states[frame >> 2] >> shift) & 3u;
}

static void set_frame_state(unsigned int frame, unsigned char state) {
    unsigned int shift = (frame & 3u) * 2u;
    unsigned char mask = (unsigned char)(3u << shift);
    frame_states[frame >> 2] =
        (unsigned char)((frame_states[frame >> 2] & (unsigned char)~mask) | (state << shift));
}

static unsigned int claim_frame_range(unsigned int first_frame, unsigned int frame_count) {
    for (unsigned int frame = first_frame; frame < first_frame + frame_count; frame++) {
        set_frame_state(frame, FRAME_ALLOCATED);
        free_frame_count--;

        volatile unsigned char *page = (volatile unsigned char *)(frame * PAGE_SIZE);
        for (unsigned int i = 0; i < PAGE_SIZE; i++) page[i] = 0;
    }
    return first_frame * PAGE_SIZE;
}

static unsigned int claim_free_frame(unsigned int frame) {
    return claim_frame_range(frame, 1);
}

static int validate_memory_map(const MultibootInfo *info) {
    unsigned int offset = 0;
    unsigned int entries = 0;
    unsigned long long map_end = (unsigned long long)info->mmap_addr + info->mmap_length;
    if (map_end > MAX_ADDRESSABLE_MEMORY) return 0;

    while (offset < info->mmap_length) {
        unsigned int remaining = info->mmap_length - offset;
        const MultibootMemoryMapEntry *entry =
            (const MultibootMemoryMapEntry *)(info->mmap_addr + offset);
        if (remaining < sizeof(entry->size) || entry->size < 20 ||
            entry->size > remaining - sizeof(entry->size)) {
            return 0;
        }

        entries++;
        offset += sizeof(entry->size) + entry->size;
    }

    return entries != 0;
}

void memory_init(unsigned int magic, unsigned int info_address) {
    usable_memory_mb = 0;
    usable_memory_bytes = 0;
    usable_memory_available = 0;
    free_frame_count = 0;
    frame_allocator_ready = 0;
    for (unsigned int i = 0; i < FRAME_STATE_BYTES; i++) {
        frame_states[i] = 0;
    }

    if (magic != MULTIBOOT_BOOTLOADER_MAGIC || !info_address) return;

    const MultibootInfo *info = (const MultibootInfo *)info_address;
    if (info->flags & MULTIBOOT_INFO_FRAMEBUFFER_INFO) {
        FramebufferInfo fb;
        fb.addr = info->framebuffer_addr;
        fb.pitch = info->framebuffer_pitch;
        fb.width = info->framebuffer_width;
        fb.height = info->framebuffer_height;
        fb.bpp = info->framebuffer_bpp;
        fb.type = info->framebuffer_type;
        fb.red_pos = info->framebuffer_red_pos;
        fb.red_size = info->framebuffer_red_size;
        fb.green_pos = info->framebuffer_green_pos;
        fb.green_size = info->framebuffer_green_size;
        fb.blue_pos = info->framebuffer_blue_pos;
        fb.blue_size = info->framebuffer_blue_size;
        fb_init(&fb);
    }

    if (!(info->flags & MULTIBOOT_INFO_MEMORY_MAP) || !info->mmap_length || !info->mmap_addr)
        return;
    if (!validate_memory_map(info)) return;

    unsigned long long usable_bytes = 0;
    unsigned int offset = 0;

    while (offset < info->mmap_length) {
        const MultibootMemoryMapEntry *entry =
            (const MultibootMemoryMapEntry *)(info->mmap_addr + offset);

        if (entry->type == 1 && entry->length && entry->base_addr < MAX_ADDRESSABLE_MEMORY) {
            unsigned long long range_start = entry->base_addr;
            unsigned long long range_end;
            if (entry->length > MAX_ADDRESSABLE_MEMORY - range_start) {
                range_end = MAX_ADDRESSABLE_MEMORY;
            } else {
                range_end = range_start + entry->length;
            }

            usable_bytes += range_end - range_start;
            if (range_start < 0x100000ULL) range_start = 0x100000ULL;
            if (range_start < range_end) {
                unsigned int first_frame =
                    (unsigned int)((range_start + PAGE_SIZE - 1) / PAGE_SIZE);
                unsigned int end_frame = (unsigned int)(range_end / PAGE_SIZE);
                for (unsigned int frame = first_frame; frame < end_frame; frame++) {
                    if (get_frame_state(frame) == FRAME_RESERVED) {
                        set_frame_state(frame, FRAME_FREE);
                        free_frame_count++;
                    }
                }
            }
        }

        offset += sizeof(entry->size) + entry->size;
    }

    unsigned int kernel_end_address = (unsigned int)(unsigned long)&kernel_end;
    unsigned int reserved_frames = (kernel_end_address + PAGE_SIZE - 1) / PAGE_SIZE;
    if (reserved_frames > FRAME_COUNT) reserved_frames = FRAME_COUNT;
    for (unsigned int frame = 0; frame < reserved_frames; frame++) {
        if (get_frame_state(frame) == FRAME_FREE) free_frame_count--;
        set_frame_state(frame, FRAME_RESERVED);
    }

    usable_memory_mb = (unsigned int)(usable_bytes / (1024ULL * 1024ULL));
    usable_memory_bytes = usable_bytes;
    usable_memory_available = 1;
    frame_allocator_ready = 1;
}

int has_usable_memory_info(void) {
    return usable_memory_available;
}

unsigned int get_usable_ram_mb(void) {
    return usable_memory_mb;
}

unsigned int get_used_ram_mb(void) {
    if (!usable_memory_available) return 0;

    unsigned long long free_bytes = (unsigned long long)free_frame_count * PAGE_SIZE;
    if (free_bytes >= usable_memory_bytes) return 0;
    unsigned long long used_bytes = usable_memory_bytes - free_bytes;
    return (unsigned int)((used_bytes + 1024ULL * 1024ULL - 1) / (1024ULL * 1024ULL));
}

unsigned int allocate_physical_frame(void) {
    if (!frame_allocator_ready || !free_frame_count) return 0;

    for (unsigned int frame = 0; frame < FRAME_COUNT; frame++) {
        if (get_frame_state(frame) == FRAME_FREE) {
            return claim_free_frame(frame);
        }
    }

    return 0;
}

unsigned int allocate_contiguous_frames(unsigned int count) {
    if (!frame_allocator_ready || !count || count > free_frame_count || count > FRAME_COUNT)
        return 0;

    unsigned int run_start = 0;
    unsigned int run_length = 0;
    for (unsigned int frame = 0; frame < FRAME_COUNT; frame++) {
        if (get_frame_state(frame) == FRAME_FREE) {
            if (!run_length) run_start = frame;
            run_length++;
            if (run_length == count) return claim_frame_range(run_start, count);
        } else {
            run_length = 0;
        }
    }

    return 0;
}

int free_contiguous_frames(unsigned int address, unsigned int count) {
    if (!frame_allocator_ready || !address || address % PAGE_SIZE || !count) return 0;

    unsigned int first_frame = address / PAGE_SIZE;
    if (first_frame >= FRAME_COUNT || count > FRAME_COUNT - first_frame) return 0;

    for (unsigned int frame = first_frame; frame < first_frame + count; frame++) {
        if (get_frame_state(frame) != FRAME_ALLOCATED) return 0;
    }
    for (unsigned int frame = first_frame; frame < first_frame + count; frame++) {
        set_frame_state(frame, FRAME_FREE);
        free_frame_count++;
    }
    return 1;
}

int free_physical_frame(unsigned int address) {
    return free_contiguous_frames(address, 1);
}

unsigned int get_free_frame_count(void) {
    return free_frame_count;
}
