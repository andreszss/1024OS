#include <sys/ramfs.h>
#include <sys/functions.h>
#include <sys/heap.h>

typedef struct {
    int used;
    int is_dir;
    char name[RAMFS_NAME_LEN];
    char *data;
    unsigned int size;
} RamfsNode;

static RamfsNode ramfs_nodes[RAMFS_MAX_NODES];

static int ramfs_find(const char *name) {
    for (int i = 0; i < RAMFS_MAX_NODES; i++) {
        if (ramfs_nodes[i].used && strcmp(ramfs_nodes[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

static int ramfs_create_node(const char *name, int is_dir) {
    if (!name || !*name) return -1;
    if (ramfs_find(name) >= 0) return -1;

    for (int i = 0; i < RAMFS_MAX_NODES; i++) {
        if (!ramfs_nodes[i].used) {
            ramfs_nodes[i].used = 1;
            ramfs_nodes[i].is_dir = is_dir;
            ramfs_nodes[i].data = 0;
            ramfs_nodes[i].size = 0;
            int len = 0;
            while (name[len] && len < RAMFS_NAME_LEN - 1) {
                ramfs_nodes[i].name[len] = name[len];
                len++;
            }
            ramfs_nodes[i].name[len] = '\0';
            return i;
        }
    }
    return -1;
}

void ramfs_init(void) {
    for (int i = 0; i < RAMFS_MAX_NODES; i++) {
        ramfs_nodes[i].used = 0;
        ramfs_nodes[i].data = 0;
        ramfs_nodes[i].size = 0;
    }
}

int ramfs_touch(const char *name) {
    return ramfs_create_node(name, 0) >= 0 ? 0 : -1;
}

int ramfs_mkdir(const char *name) {
    return ramfs_create_node(name, 1) >= 0 ? 0 : -1;
}

int ramfs_write(const char *name, const char *data) {
    int idx = ramfs_find(name);
    if (idx < 0) {
        idx = ramfs_create_node(name, 0);
        if (idx < 0) return -1;
    }
    if (ramfs_nodes[idx].is_dir) return -1;

    if (ramfs_nodes[idx].data) {
        kfree(ramfs_nodes[idx].data);
        ramfs_nodes[idx].data = 0;
    }

    unsigned int len = 0;
    while (data[len]) len++;

    char *buf = (char *)kmalloc(len + 1);
    if (!buf) return -1;

    for (unsigned int i = 0; i <= len; i++) {
        buf[i] = data[i];
    }
    ramfs_nodes[idx].data = buf;
    ramfs_nodes[idx].size = len;
    return 0;
}

int ramfs_read(const char *name) {
    int idx = ramfs_find(name);
    if (idx < 0 || ramfs_nodes[idx].is_dir) return -1;

    if (ramfs_nodes[idx].data) {
        print(ramfs_nodes[idx].data, 0x0F);
    }
    print("\n", 0x07);
    return 0;
}

int ramfs_rm(const char *name) {
    int idx = ramfs_find(name);
    if (idx < 0) return -1;

    if (ramfs_nodes[idx].data) {
        kfree(ramfs_nodes[idx].data);
        ramfs_nodes[idx].data = 0;
    }
    ramfs_nodes[idx].used = 0;
    ramfs_nodes[idx].size = 0;
    return 0;
}

void ramfs_ls(void) {
    int count = 0;
    for (int i = 0; i < RAMFS_MAX_NODES; i++) {
        if (!ramfs_nodes[i].used) continue;
        print("  ", 0x07);
        if (ramfs_nodes[i].is_dir) {
            print(ramfs_nodes[i].name, 0x0B);
            print("/\n", 0x0B);
        } else {
            print(ramfs_nodes[i].name, 0x0F);
            print("\n", 0x0F);
        }
        count++;
    }
    if (count == 0) {
        print("(ramfs vacio)\n", 0x07);
    }
}

void ramfs_visit_entries(RamfsEntryVisitor visitor, void *context) {
    if (!visitor) return;
    for (int i = 0; i < RAMFS_MAX_NODES; i++) {
        if (ramfs_nodes[i].used) {
            visitor(ramfs_nodes[i].name, ramfs_nodes[i].is_dir, context);
        }
    }
}
