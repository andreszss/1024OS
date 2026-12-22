#include <fs/ramfs.h>
#include <lib/functions.h>
#include <mm/heap.h>

typedef struct {
    int used;
    int is_dir;
    char name[RAMFS_NAME_LEN];
    char *data;
    unsigned int size;
} RamfsNode;

static RamfsNode ramfs_nodes[RAMFS_MAX_NODES];

static int ramfs_normalize_path(const char *path, char *normalized) {
    if (!path) return 0;

    unsigned int length = 0;
    while (path[length] && length < RAMFS_NAME_LEN) length++;
    if (length >= RAMFS_NAME_LEN) return 0;
    if (length && path[length - 1] == '/') length--;
    if (!length) return 0;

    for (unsigned int i = 0; i < length; i++) {
        normalized[i] = path[i];
    }
    normalized[length] = '\0';

    unsigned int component_start = 0;
    for (unsigned int i = 0; i <= length; i++) {
        if (i != length && normalized[i] != '/') continue;
        unsigned int component_length = i - component_start;
        if (!component_length || (component_length == 1 && normalized[component_start] == '.') ||
            (component_length == 2 && normalized[component_start] == '.' &&
             normalized[component_start + 1] == '.'))
            return 0;
        component_start = i + 1;
    }
    return 1;
}

static int ramfs_find(const char *name) {
    for (int i = 0; i < RAMFS_MAX_NODES; i++) {
        if (ramfs_nodes[i].used && strcmp(ramfs_nodes[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

static int ramfs_parent_exists(const char *name) {
    int parent_length = -1;
    for (int i = 0; name[i]; i++) {
        if (name[i] == '/') parent_length = i;
    }
    if (parent_length < 0) return 1;

    char parent[RAMFS_NAME_LEN];
    for (int i = 0; i < parent_length; i++) {
        parent[i] = name[i];
    }
    parent[parent_length] = '\0';
    int parent_index = ramfs_find(parent);
    return parent_index >= 0 && ramfs_nodes[parent_index].is_dir;
}

static int ramfs_create_node(const char *name, int is_dir) {
    if (!name || !*name || ramfs_find(name) >= 0 || !ramfs_parent_exists(name)) return -1;

    for (int i = 0; i < RAMFS_MAX_NODES; i++) {
        if (!ramfs_nodes[i].used) {
            unsigned int length = 0;
            while (name[length]) length++;
            for (unsigned int j = 0; j <= length; j++) {
                ramfs_nodes[i].name[j] = name[j];
            }
            ramfs_nodes[i].used = 1;
            ramfs_nodes[i].is_dir = is_dir;
            ramfs_nodes[i].data = 0;
            ramfs_nodes[i].size = 0;
            return i;
        }
    }
    return -1;
}

void ramfs_init(void) {
    for (int i = 0; i < RAMFS_MAX_NODES; i++) {
        if (ramfs_nodes[i].data) kfree(ramfs_nodes[i].data);
        ramfs_nodes[i].used = 0;
        ramfs_nodes[i].data = 0;
        ramfs_nodes[i].size = 0;
    }
}

int ramfs_touch(const char *name) {
    char normalized[RAMFS_NAME_LEN];
    if (!ramfs_normalize_path(name, normalized)) return -1;
    return ramfs_create_node(normalized, 0) >= 0 ? 0 : -1;
}

int ramfs_mkdir(const char *name) {
    char normalized[RAMFS_NAME_LEN];
    if (!ramfs_normalize_path(name, normalized)) return -1;
    return ramfs_create_node(normalized, 1) >= 0 ? 0 : -1;
}

int ramfs_write(const char *name, const char *data) {
    char normalized[RAMFS_NAME_LEN];
    if (!ramfs_normalize_path(name, normalized) || !data) return -1;

    int idx = ramfs_find(normalized);
    if (idx >= 0 && ramfs_nodes[idx].is_dir) return -1;
    if (idx < 0 && !ramfs_parent_exists(normalized)) return -1;

    unsigned int len = 0;
    while (data[len]) len++;
    char *buf = (char *)kmalloc(len + 1);
    if (!buf) return -1;
    for (unsigned int i = 0; i <= len; i++) {
        buf[i] = data[i];
    }

    if (idx < 0) {
        idx = ramfs_create_node(normalized, 0);
        if (idx < 0) {
            kfree(buf);
            return -1;
        }
    }
    if (ramfs_nodes[idx].data) kfree(ramfs_nodes[idx].data);
    ramfs_nodes[idx].data = buf;
    ramfs_nodes[idx].size = len;
    return 0;
}

int ramfs_read(const char *name) {
    char normalized[RAMFS_NAME_LEN];
    if (!ramfs_normalize_path(name, normalized)) return -1;
    int idx = ramfs_find(normalized);
    if (idx < 0 || ramfs_nodes[idx].is_dir) return -1;

    if (ramfs_nodes[idx].data) print(ramfs_nodes[idx].data, 0x0F);
    print("\n", 0x07);
    return 0;
}

int ramfs_read_file(const char *name, char *buffer, unsigned int capacity, unsigned int *size) {
    char normalized[RAMFS_NAME_LEN];
    if (!ramfs_normalize_path(name, normalized) || !buffer || !capacity) return -1;
    int idx = ramfs_find(normalized);
    if (idx < 0 || ramfs_nodes[idx].is_dir || ramfs_nodes[idx].size >= capacity) return -1;

    for (unsigned int i = 0; i < ramfs_nodes[idx].size; i++) {
        buffer[i] = ramfs_nodes[idx].data[i];
    }
    buffer[ramfs_nodes[idx].size] = '\0';
    if (size) *size = ramfs_nodes[idx].size;
    return 0;
}

int ramfs_file_size(const char *name, unsigned int *size) {
    char normalized[RAMFS_NAME_LEN];
    if (!size || !ramfs_normalize_path(name, normalized)) return -1;
    int idx = ramfs_find(normalized);
    if (idx < 0 || ramfs_nodes[idx].is_dir) return -1;
    *size = ramfs_nodes[idx].size;
    return 0;
}

int ramfs_read_bytes(const char *name, unsigned int offset, unsigned char *buffer,
                     unsigned int length) {
    char normalized[RAMFS_NAME_LEN];
    if ((!buffer && length) || !ramfs_normalize_path(name, normalized)) return -1;
    int idx = ramfs_find(normalized);
    if (idx < 0 || ramfs_nodes[idx].is_dir || offset > ramfs_nodes[idx].size ||
        length > ramfs_nodes[idx].size - offset) {
        return -1;
    }
    if (length && !ramfs_nodes[idx].data) return -1;
    for (unsigned int i = 0; i < length; i++) {
        buffer[i] = (unsigned char)ramfs_nodes[idx].data[offset + i];
    }
    return 0;
}

int ramfs_rm(const char *name) {
    char normalized[RAMFS_NAME_LEN];
    if (!ramfs_normalize_path(name, normalized)) return -1;
    int idx = ramfs_find(normalized);
    if (idx < 0) return -1;

    if (ramfs_nodes[idx].is_dir) {
        unsigned int length = 0;
        while (normalized[length]) length++;
        for (int i = 0; i < RAMFS_MAX_NODES; i++) {
            if (!ramfs_nodes[i].used) continue;
            unsigned int j = 0;
            while (j < length && ramfs_nodes[i].name[j] == normalized[j]) j++;
            if (j == length && ramfs_nodes[i].name[j] == '/') return -1;
        }
    }

    if (ramfs_nodes[idx].data) kfree(ramfs_nodes[idx].data);
    ramfs_nodes[idx].used = 0;
    ramfs_nodes[idx].data = 0;
    ramfs_nodes[idx].size = 0;
    return 0;
}

int ramfs_is_directory(const char *path) {
    if (!path || !*path) return 1;
    char normalized[RAMFS_NAME_LEN];
    if (!ramfs_normalize_path(path, normalized)) return 0;
    int idx = ramfs_find(normalized);
    return idx >= 0 && ramfs_nodes[idx].is_dir;
}

int ramfs_visit_directory(const char *path, RamfsEntryVisitor visitor, void *context) {
    if (!visitor) return -1;

    char directory[RAMFS_NAME_LEN];
    int has_directory = path && *path;
    if (has_directory && !ramfs_normalize_path(path, directory)) return -1;
    if (has_directory && !ramfs_is_directory(directory)) return -1;

    unsigned int prefix_length = 0;
    while (has_directory && directory[prefix_length]) prefix_length++;
    if (has_directory) prefix_length++;

    for (int i = 0; i < RAMFS_MAX_NODES; i++) {
        if (!ramfs_nodes[i].used) continue;
        const char *name = ramfs_nodes[i].name;
        if (has_directory) {
            unsigned int j = 0;
            while (j < prefix_length - 1 && name[j] == directory[j]) j++;
            if (j != prefix_length - 1 || name[j] != '/') continue;
            name += prefix_length;
        }

        int is_direct_child = 1;
        for (unsigned int j = 0; name[j]; j++) {
            if (name[j] == '/') {
                is_direct_child = 0;
                break;
            }
        }
        if (is_direct_child) {
            visitor(name, ramfs_nodes[i].is_dir, context);
        }
    }
    return 0;
}

void ramfs_visit_entries(RamfsEntryVisitor visitor, void *context) {
    (void)ramfs_visit_directory("", visitor, context);
}

typedef struct {
    int count;
} RamfsListContext;

static void ramfs_print_entry(const char *name, int is_dir, void *context) {
    RamfsListContext *list = (RamfsListContext *)context;
    print("  ", 0x07);
    print(name, is_dir ? 0x0B : 0x0F);
    if (is_dir) print("/", 0x0B);
    print("\n", 0x07);
    list->count++;
}

int ramfs_ls_directory(const char *path) {
    RamfsListContext list = {0};
    if (ramfs_visit_directory(path, ramfs_print_entry, &list) != 0) return -1;
    if (list.count == 0) {
        print(path && *path ? "(empty directory)\n" : "(ramfs empty)\n", 0x07);
    }
    return 0;
}

void ramfs_ls(void) {
    (void)ramfs_ls_directory("");
}
