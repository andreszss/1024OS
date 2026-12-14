#include <sys/vfs.h>
#include <sys/diskfs.h>
#include <sys/functions.h>
#include <sys/iso9660.h>
#include <sys/ramfs.h>

static void vfs_iso_print(const Iso9660Entry *entry, void *context) {
    (void)context;
    print("  ", 0x07);
    if (entry->flags & 0x02) {
        print(entry->name, 0x0B);
        print("/\n", 0x0B);
    } else {
        print(entry->name, 0x0F);
        print("\n", 0x0F);
    }
}

int vfs_is_ram_path(const char *path, const char **subpath) {
    if (!path) return 0;
    if (strcmp(path, "/ram") == 0) {
        if (subpath) *subpath = "";
        return 1;
    }
    if (strncmp(path, "/ram/", 5) == 0) {
        if (subpath) *subpath = path + 5;
        return 1;
    }
    return 0;
}

int vfs_ls(const char *path) {
    const char *sub = "";
    if (vfs_is_ram_path(path, &sub)) {
        ramfs_ls();
        return 0;
    }
    if (path && (strcmp(path, "/disk") == 0 || strncmp(path, "/disk/", 6) == 0)) {
        return diskfs_ls();
    }
    if (!iso9660_is_ready()) {
        print("ls: ISO9660 no disponible (prueba 'ls /ram').\n", 0x0C);
        return -1;
    }
    return iso9660_list_directory(path ? path : "", vfs_iso_print, 0);
}

int vfs_cat(const char *path) {
    const char *sub = "";
    if (vfs_is_ram_path(path, &sub)) {
        if (!*sub || ramfs_read(sub) != 0) {
            print("cat: archivo no encontrado en /ram.\n", 0x0C);
            return -1;
        }
        return 0;
    }
    if (path && strncmp(path, "/disk/", 6) == 0) {
        if (diskfs_read(path + 6) != 0) {
            print("cat: archivo no encontrado en /disk.\n", 0x0C);
            return -1;
        }
        return 0;
    }
    Iso9660Entry entry;
    if (!iso9660_is_ready() || iso9660_find_file(path, &entry) <= 0 || (entry.flags & 0x02)) {
        print("cat: archivo no encontrado.\n", 0x0C);
        return -1;
    }
    unsigned char buf[512];
    unsigned int offset = 0;
    while (offset < entry.size) {
        int bytes = iso9660_read_file(&entry, offset, buf, sizeof(buf));
        if (bytes <= 0) break;
        for (int i = 0; i < bytes; i++) {
            put_char((char)buf[i], 0x0F);
        }
        offset += (unsigned int)bytes;
    }
    print("\n", 0x07);
    return 0;
}
