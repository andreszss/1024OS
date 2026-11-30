#ifndef ISO9660_H
#define ISO9660_H

#include <sys/cpu.h>

#define ISO9660_BLOCK_SIZE 2048u
#define ISO9660_DESCRIPTOR_START 16u
#define ISO9660_DESCRIPTOR_LIMIT 80u
#define ISO9660_MAX_DEPTH 40u
#define ISO9660_COMPONENT_SIZE 80u

#define ATAPI_STATUS_ERR 0x01
#define ATAPI_STATUS_DRQ 0x08
#define ATAPI_STATUS_DF  0x20
#define ATAPI_STATUS_BSY 0x80

typedef struct {
    unsigned int extent_lba;
    unsigned int size;
    unsigned char flags;
    char name[256];
} Iso9660Entry;

typedef struct {
    unsigned int extent_lba;
    unsigned int size;
    char name[ISO9660_COMPONENT_SIZE];
} Iso9660Directory;

typedef struct {
    const char *name;
    Iso9660Entry *result;
    int found;
} Iso9660FindContext;

typedef void (*Iso9660EntryVisitor)(const Iso9660Entry *entry, void *context);

static unsigned short atapi_io_base;
static unsigned short atapi_control_base;
static unsigned char atapi_drive_select;
static int atapi_device_ready;
static int iso9660_ready;
static unsigned int iso9660_root_lba;
static unsigned int iso9660_root_size;
static unsigned char iso9660_sector[ISO9660_BLOCK_SIZE];
static Iso9660Directory iso9660_cwd[ISO9660_MAX_DEPTH];
static Iso9660Directory iso9660_path_stack[ISO9660_MAX_DEPTH];
static unsigned int iso9660_cwd_depth;
static unsigned int iso9660_path_depth;

static void atapi_delay(unsigned short control_base) {
    for (unsigned int i = 0; i < 4; i++) inb(control_base);
}

static int atapi_wait_status(unsigned short io_base, int require_data,
                             unsigned char *status_out) {
    for (unsigned int attempt = 0; attempt < 1000000; attempt++) {
        unsigned char status = inb(io_base + 7);
        if (status == 0 || status == 0xFF) return 0;
        if (status & ATAPI_STATUS_BSY) continue;
        if (status & (ATAPI_STATUS_ERR | ATAPI_STATUS_DF)) return 0;
        if (require_data && !(status & ATAPI_STATUS_DRQ)) continue;
        *status_out = status;
        return 1;
    }
    return 0;
}

static int atapi_probe(unsigned short io_base, unsigned short control_base,
                       unsigned char drive_select) {
    unsigned char status;
    unsigned short identify_word_zero = 0;

    outb(control_base, 0x02);
    outb(io_base + 6, drive_select);
    atapi_delay(control_base);
    if (!atapi_wait_status(io_base, 0, &status)) return 0;

    outb(io_base + 1, 0);
    outb(io_base + 4, 0);
    outb(io_base + 5, 0);
    outb(io_base + 7, 0xA1);
    if (!atapi_wait_status(io_base, 1, &status)) return 0;

    for (unsigned int word = 0; word < 256; word++) {
        unsigned short value = inw(io_base);
        if (word == 0) identify_word_zero = value;
    }

    return (identify_word_zero & 0xC000) == 0x8000;
}

static int atapi_read_block(unsigned int lba, unsigned char *buffer) {
    if (!atapi_device_ready) return 0;

    unsigned char status;
    unsigned char packet[12] = {0};
    unsigned int transferred = 0;
    int valid = 1;

    outb(atapi_control_base, 0x02);
    outb(atapi_io_base + 6, atapi_drive_select);
    atapi_delay(atapi_control_base);
    if (!atapi_wait_status(atapi_io_base, 0, &status)) return 0;

    outb(atapi_io_base + 1, 0);
    outb(atapi_io_base + 4, 0x00);
    outb(atapi_io_base + 5, 0x08);
    outb(atapi_io_base + 7, 0xA0);
    if (!atapi_wait_status(atapi_io_base, 1, &status)) return 0;

    packet[0] = 0x28;
    packet[2] = (unsigned char)(lba >> 24);
    packet[3] = (unsigned char)(lba >> 16);
    packet[4] = (unsigned char)(lba >> 8);
    packet[5] = (unsigned char)lba;
    packet[8] = 1;
    for (unsigned int i = 0; i < sizeof(packet); i += 2) {
        unsigned short word = packet[i] | ((unsigned short)packet[i + 1] << 8);
        outw(atapi_io_base, word);
    }

    for (unsigned int phase = 0; phase < 16; phase++) {
        if (!atapi_wait_status(atapi_io_base, 0, &status)) return 0;
        if (!(status & ATAPI_STATUS_DRQ)) {
            return valid && transferred == ISO9660_BLOCK_SIZE;
        }

        unsigned int phase_bytes =
            ((unsigned int)inb(atapi_io_base + 5) << 8) | inb(atapi_io_base + 4);
        if (!phase_bytes) return 0;
        if (phase_bytes > ISO9660_BLOCK_SIZE - transferred) valid = 0;

        for (unsigned int offset = 0; offset < phase_bytes; offset += 2) {
            unsigned short word = inw(atapi_io_base);
            if (transferred + offset < ISO9660_BLOCK_SIZE)
                buffer[transferred + offset] = (unsigned char)word;
            if (transferred + offset + 1 < ISO9660_BLOCK_SIZE)
                buffer[transferred + offset + 1] = (unsigned char)(word >> 8);
        }
        if (!valid) return 0;
        transferred += phase_bytes;
    }

    return 0;
}

static unsigned int iso9660_read_le32(const unsigned char *data) {
    return (unsigned int)data[0] |
           ((unsigned int)data[1] << 8) |
           ((unsigned int)data[2] << 16) |
           ((unsigned int)data[3] << 24);
}

static unsigned int iso9660_read_be32(const unsigned char *data) {
    return ((unsigned int)data[0] << 24) |
           ((unsigned int)data[1] << 16) |
           ((unsigned int)data[2] << 8) |
           (unsigned int)data[3];
}

static int iso9660_read_dual32(const unsigned char *data, unsigned int *value) {
    unsigned int little_endian = iso9660_read_le32(data);
    if (little_endian != iso9660_read_be32(data + 4)) return 0;
    *value = little_endian;
    return 1;
}

static int iso9660_parse_entry(const unsigned char *record, unsigned int record_size,
                               Iso9660Entry *entry) {
    if (record_size < 34) return -1;

    unsigned int identifier_size = record[32];
    if (identifier_size > record_size - 33) return -1;
    if (identifier_size == 1 && (record[33] == 0 || record[33] == 1)) return 0;
    if (record[25] & 0x80) return -1;

    unsigned int extent_lba, size;
    if (!iso9660_read_dual32(record + 2, &extent_lba) ||
        !iso9660_read_dual32(record + 10, &size)) return -1;

    unsigned int block_count = size / ISO9660_BLOCK_SIZE;
    if (size % ISO9660_BLOCK_SIZE) block_count++;
    if (extent_lba > 0xFFFFFFFFu - block_count) return -1;

    unsigned int name_size = 0;
    while (name_size < identifier_size && record[33 + name_size] != ';') name_size++;
    if (name_size && record[33 + name_size - 1] == '.') name_size--;
    if (!name_size) return 0;

    for (unsigned int i = 0; i < name_size; i++) {
        entry->name[i] = (char)record[33 + i];
    }
    entry->name[name_size] = '\0';
    entry->extent_lba = extent_lba;
    entry->size = size;
    entry->flags = record[25];
    return 1;
}

static int iso9660_scan_directory(unsigned int directory_lba, unsigned int directory_size,
                                  Iso9660EntryVisitor visitor, void *context) {
    unsigned int offset = 0;
    int entries = 0;

    while (offset < directory_size) {
        unsigned int block_offset = offset % ISO9660_BLOCK_SIZE;
        unsigned int block_start = offset - block_offset;
        unsigned int block_size = directory_size - block_start;
        if (block_size > ISO9660_BLOCK_SIZE) block_size = ISO9660_BLOCK_SIZE;
        if (!atapi_read_block(directory_lba + block_start / ISO9660_BLOCK_SIZE,
                              iso9660_sector)) return -1;

        unsigned int record_size = iso9660_sector[block_offset];
        if (!record_size) {
            offset = block_start + ISO9660_BLOCK_SIZE;
            continue;
        }
        if (record_size > block_size - block_offset) return -1;

        Iso9660Entry entry;
        int parsed = iso9660_parse_entry(&iso9660_sector[block_offset],
                                         record_size, &entry);
        if (parsed < 0) return -1;
        if (parsed > 0) {
            if (visitor) visitor(&entry, context);
            entries++;
        }
        offset += record_size;
    }

    return entries;
}

int iso9660_initialize(void) {
    static const unsigned short io_bases[] = {0x1F0, 0x170};
    static const unsigned short control_bases[] = {0x3F6, 0x376};
    atapi_device_ready = 0;
    iso9660_ready = 0;

    for (unsigned int channel = 0; channel < 2 && !atapi_device_ready; channel++) {
        for (unsigned int drive = 0; drive < 2; drive++) {
            unsigned char selection = (unsigned char)(0xA0 | (drive << 4));
            if (!atapi_probe(io_bases[channel], control_bases[channel], selection)) continue;
            atapi_io_base = io_bases[channel];
            atapi_control_base = control_bases[channel];
            atapi_drive_select = selection;
            atapi_device_ready = 1;
            break;
        }
    }
    if (!atapi_device_ready) return 0;

    for (unsigned int lba = ISO9660_DESCRIPTOR_START;
         lba < ISO9660_DESCRIPTOR_LIMIT; lba++) {
        if (!atapi_read_block(lba, iso9660_sector)) return 0;
        if (iso9660_sector[1] != 'C' || iso9660_sector[2] != 'D' ||
            iso9660_sector[3] != '0' || iso9660_sector[4] != '0' ||
            iso9660_sector[5] != '1' || iso9660_sector[6] != 1) return 0;

        if (iso9660_sector[0] == 255) break;
        if (iso9660_sector[0] != 1) continue;

        unsigned int block_size =
            (unsigned int)iso9660_sector[128] |
            ((unsigned int)iso9660_sector[129] << 8);
        unsigned int block_size_be =
            ((unsigned int)iso9660_sector[130] << 8) | iso9660_sector[131];
        unsigned char *root_record = &iso9660_sector[156];
        unsigned int root_record_size = root_record[0];
        if (block_size != ISO9660_BLOCK_SIZE || block_size_be != block_size ||
            root_record_size < 34 || root_record_size > ISO9660_BLOCK_SIZE - 156 ||
            root_record[32] != 1 || root_record[33] != 0 ||
            !(root_record[25] & 0x02) ||
            !iso9660_read_dual32(root_record + 2, &iso9660_root_lba) ||
            !iso9660_read_dual32(root_record + 10, &iso9660_root_size)) return 0;
        unsigned int root_blocks = iso9660_root_size / ISO9660_BLOCK_SIZE;
        if (iso9660_root_size % ISO9660_BLOCK_SIZE) root_blocks++;
        if (!iso9660_root_size || iso9660_root_lba > 0xFFFFFFFFu - root_blocks) return 0;

        iso9660_cwd_depth = 0;
        iso9660_cwd[0].extent_lba = iso9660_root_lba;
        iso9660_cwd[0].size = iso9660_root_size;
        iso9660_cwd[0].name[0] = '\0';
        iso9660_ready = 1;
        return 1;
    }

    return 0;
}

int iso9660_is_ready(void) {
    return iso9660_ready;
}

static int iso9660_name_equal(const char *left, const char *right) {
    while (*left && *right) {
        char a = *left++;
        char b = *right++;
        if (a >= 'a' && a <= 'z') a -= 'a' - 'A';
        if (b >= 'a' && b <= 'z') b -= 'a' - 'A';
        if (a != b) return 0;
    }
    return *left == '\0' && *right == '\0';
}

static void iso9660_find_visitor(const Iso9660Entry *entry, void *context) {
    Iso9660FindContext *search = context;
    if (!search->found && iso9660_name_equal(entry->name, search->name)) {
        search->result->extent_lba = entry->extent_lba;
        search->result->size = entry->size;
        search->result->flags = entry->flags;
        for (unsigned int i = 0; i < sizeof(entry->name); i++) {
            search->result->name[i] = entry->name[i];
            if (!entry->name[i]) break;
        }
        search->found = 1;
    }
}

static int iso9660_find_in_directory(const Iso9660Directory *directory,
                                     const char *name, Iso9660Entry *entry) {
    Iso9660FindContext search = {name, entry, 0};
    int result = iso9660_scan_directory(directory->extent_lba, directory->size,
                                        iso9660_find_visitor, &search);
    if (result < 0) return -1;
    return search.found;
}

static void iso9660_copy_directory(Iso9660Directory *destination,
                                   const Iso9660Directory *source) {
    destination->extent_lba = source->extent_lba;
    destination->size = source->size;
    for (unsigned int i = 0; i < ISO9660_COMPONENT_SIZE; i++) {
        destination->name[i] = source->name[i];
    }
}

static int iso9660_directory_from_entry(Iso9660Directory *directory,
                                        const Iso9660Entry *entry) {
    unsigned int length = 0;
    while (entry->name[length] && length < ISO9660_COMPONENT_SIZE - 1) {
        directory->name[length] = entry->name[length];
        length++;
    }
    if (entry->name[length]) return 0;

    directory->extent_lba = entry->extent_lba;
    directory->size = entry->size;
    directory->name[length] = '\0';
    return 1;
}

static int iso9660_resolve_directory(const char *path) {
    if (!iso9660_ready) return -1;
    if (!path) path = "";

    if (*path == '/') {
        iso9660_copy_directory(&iso9660_path_stack[0], &iso9660_cwd[0]);
        iso9660_path_depth = 0;
        path++;
    } else {
        iso9660_path_depth = iso9660_cwd_depth;
        for (unsigned int i = 0; i <= iso9660_cwd_depth; i++) {
            iso9660_copy_directory(&iso9660_path_stack[i], &iso9660_cwd[i]);
        }
    }

    while (*path) {
        while (*path == '/') path++;
        if (!*path) break;

        char component[ISO9660_COMPONENT_SIZE];
        unsigned int length = 0;
        while (path[length] && path[length] != '/') {
            if (length >= sizeof(component) - 1) return 0;
            component[length] = path[length];
            length++;
        }
        component[length] = '\0';
        path += length;

        if (length == 1 && component[0] == '.') continue;
        if (length == 2 && component[0] == '.' && component[1] == '.') {
            if (iso9660_path_depth) iso9660_path_depth--;
            continue;
        }

        if (iso9660_path_depth + 1 >= ISO9660_MAX_DEPTH) return 0;
        Iso9660Entry child;
        int found = iso9660_find_in_directory(
            &iso9660_path_stack[iso9660_path_depth], component, &child);
        if (found <= 0) return found;
        if (!(child.flags & 0x02)) return 0;
        if (!iso9660_directory_from_entry(
                &iso9660_path_stack[iso9660_path_depth + 1], &child)) return 0;
        iso9660_path_depth++;
    }
    return 1;
}

int iso9660_change_directory(const char *path) {
    int resolved = iso9660_resolve_directory(path);
    if (resolved <= 0) return resolved;

    iso9660_cwd_depth = iso9660_path_depth;
    for (unsigned int i = 0; i <= iso9660_cwd_depth; i++) {
        iso9660_copy_directory(&iso9660_cwd[i], &iso9660_path_stack[i]);
    }
    return 1;
}

int iso9660_get_current_path(char *buffer, unsigned int capacity) {
    if (!iso9660_ready || capacity < 2) return 0;

    unsigned int offset = 0;
    buffer[offset++] = '/';
    for (unsigned int directory = 1; directory <= iso9660_cwd_depth; directory++) {
        if (directory > 1) {
            if (offset + 1 >= capacity) return 0;
            buffer[offset++] = '/';
        }
        for (unsigned int i = 0; iso9660_cwd[directory].name[i]; i++) {
            if (offset + 1 >= capacity) return 0;
            buffer[offset++] = iso9660_cwd[directory].name[i];
        }
    }
    buffer[offset] = '\0';
    return 1;
}

int iso9660_list_directory(const char *path, Iso9660EntryVisitor visitor,
                           void *context) {
    int resolved = iso9660_resolve_directory(path);
    if (resolved <= 0) return -1;
    Iso9660Directory *directory = &iso9660_path_stack[iso9660_path_depth];
    return iso9660_scan_directory(directory->extent_lba, directory->size,
                                  visitor, context);
}

int iso9660_find_file(const char *path, Iso9660Entry *entry) {
    if (!path || !*path) return 0;
    unsigned int length = 0;
    int last_slash = -1;
    while (path[length]) {
        if (path[length] == '/') last_slash = (int)length;
        if (length >= ISO9660_COMPONENT_SIZE - 1) return 0;
        length++;
    }
    if (!length) return 0;

    const char *name = path;
    char parent[ISO9660_COMPONENT_SIZE];
    if (last_slash >= 0) {
        name = &path[last_slash + 1];
        if (!*name) return 0;
        if (last_slash == 0) {
            parent[0] = '/';
            parent[1] = '\0';
        } else {
            for (int i = 0; i < last_slash; i++) parent[i] = path[i];
            parent[last_slash] = '\0';
        }
    } else {
        parent[0] = '\0';
    }

    int resolved = iso9660_resolve_directory(parent);
    if (resolved <= 0) return resolved;
    return iso9660_find_in_directory(
        &iso9660_path_stack[iso9660_path_depth], name, entry);
}

int iso9660_read_file(const Iso9660Entry *entry, unsigned int offset,
                      unsigned char *buffer, unsigned int capacity) {
    if (!iso9660_ready || (entry->flags & 0x02)) return -1;
    if (offset >= entry->size || !capacity) return 0;

    unsigned int remaining = entry->size - offset;
    if (remaining > capacity) remaining = capacity;
    unsigned int copied = 0;

    while (copied < remaining) {
        unsigned int position = offset + copied;
        unsigned int block_offset = position % ISO9660_BLOCK_SIZE;
        unsigned int block_lba = entry->extent_lba + position / ISO9660_BLOCK_SIZE;
        if (!atapi_read_block(block_lba, iso9660_sector)) return -1;

        unsigned int amount = ISO9660_BLOCK_SIZE - block_offset;
        if (amount > remaining - copied) amount = remaining - copied;
        for (unsigned int i = 0; i < amount; i++) {
            buffer[copied + i] = iso9660_sector[block_offset + i];
        }
        copied += amount;
    }
    return (int)copied;
}

#endif
