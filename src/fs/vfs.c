#include <drivers/ata.h>
#include <fs/diskfs.h>
#include <fs/iso9660.h>
#include <fs/ramfs.h>
#include <fs/vfs.h>
#include <lib/functions.h>

static char vfs_cwd[80] = "/";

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

typedef struct {
    VfsEntryVisitor visitor;
    void *context;
} VfsVisitorContext;

static void vfs_iso_visit(const Iso9660Entry *entry, void *context) {
    VfsVisitorContext *visitor_context = (VfsVisitorContext *)context;
    if (strcmp(entry->name, ".") == 0 || strcmp(entry->name, "..") == 0) return;
    visitor_context->visitor(entry->name, (entry->flags & 0x02) != 0, visitor_context->context);
}

static void vfs_ram_visit(const char *name, int is_dir, void *context) {
    VfsVisitorContext *visitor_context = (VfsVisitorContext *)context;
    visitor_context->visitor(name, is_dir, visitor_context->context);
}

static void vfs_disk_visit(const char *name, void *context) {
    VfsVisitorContext *visitor_context = (VfsVisitorContext *)context;
    visitor_context->visitor(name, 0, visitor_context->context);
}

int vfs_is_cdrom_path(const char *path, const char **subpath) {
    if (!path) return 0;
    if (strcmp(path, "/media/cdrom") == 0 || strcmp(path, "/media/cdrom/") == 0) {
        if (subpath) *subpath = "/";
        return 1;
    }
    if (strncmp(path, "/media/cdrom/", 13) == 0) {
        if (subpath) *subpath = path + 12;
        return 1;
    }
    return 0;
}

int vfs_is_disk_path(const char *path, const char **subpath) {
    if (!path) return 0;
    if (strcmp(path, "/mnt/disk") == 0 || strcmp(path, "/mnt/disk/") == 0) {
        if (subpath) *subpath = "";
        return 1;
    }
    if (strncmp(path, "/mnt/disk/", 10) == 0) {
        if (subpath) *subpath = path + 10;
        return 1;
    }
    return 0;
}

int vfs_is_ram_path(const char *path, const char **subpath) {
    if (!path) return 0;
    if (strcmp(path, "/root") == 0 || strcmp(path, "/root/") == 0) {
        if (subpath) *subpath = "";
        return 1;
    }
    if (strncmp(path, "/root/", 6) == 0) {
        if (subpath) *subpath = path + 6;
        return 1;
    }
    return 0;
}

void vfs_init(void) {}

static int vfs_copy_path(char *destination, unsigned int capacity, const char *source) {
    unsigned int length = 0;
    while (source[length]) {
        if (length + 1 >= capacity) return 0;
        destination[length] = source[length];
        length++;
    }
    destination[length] = '\0';
    return 1;
}

static const char *vfs_resolve_path(const char *path, char *buffer, unsigned int capacity) {
    if (!path || !*path || strcmp(path, ".") == 0) return vfs_cwd;
    if (path[0] == '/') return path;

    if (!vfs_copy_path(buffer, capacity, vfs_cwd)) return 0;
    unsigned int length = 0;
    while (buffer[length]) length++;
    if (length > 1 && buffer[length - 1] == '/') {
        length--;
    }
    if (length == 1 && buffer[0] == '/') {
        /* Root already ends with '/' */
    } else {
        if (length + 1 >= capacity) return 0;
        buffer[length++] = '/';
    }
    for (unsigned int i = 0; path[i]; i++) {
        if (length + 1 >= capacity) return 0;
        buffer[length++] = path[i];
    }
    buffer[length] = '\0';
    return buffer;
}

static int vfs_set_cwd(const char *path) {
    unsigned int length = 0;
    while (path[length]) length++;
    while (length > 1 && path[length - 1] == '/') length--;
    if (length >= sizeof(vfs_cwd)) return 0;
    for (unsigned int i = 0; i < length; i++) {
        vfs_cwd[i] = path[i];
    }
    vfs_cwd[length] = '\0';
    return 1;
}

int vfs_resolve_ramfs_path(const char *path, char *buffer, unsigned int capacity) {
    if (!path || !*path || !buffer || !capacity) return -1;

    char resolved_path[160];
    const char *target = vfs_resolve_path(path, resolved_path, sizeof(resolved_path));
    if (!target) return -1;

    const char *subpath = target;
    if (vfs_is_ram_path(target, &subpath)) {
        if (!vfs_copy_path(buffer, capacity, subpath)) return -1;
        return 0;
    }
    return -1;
}

int vfs_visit_directory(const char *path, VfsEntryVisitor visitor, void *context) {
    if (!visitor) return -1;

    char resolved_path[160];
    const char *target = vfs_resolve_path(path, resolved_path, sizeof(resolved_path));
    if (!target) return -1;

    VfsVisitorContext visitor_context = {visitor, context};
    const char *subpath = "";
    if (vfs_is_disk_path(target, &subpath)) {
        return diskfs_visit_entries(vfs_disk_visit, &visitor_context);
    }
    if (vfs_is_ram_path(target, &subpath)) {
        return ramfs_visit_directory(subpath, vfs_ram_visit, &visitor_context);
    }
    if (vfs_is_cdrom_path(target, &subpath)) {
        target = subpath;
    }
    if (!iso9660_is_ready()) return -1;
    return iso9660_list_directory(target, vfs_iso_visit, &visitor_context) == 0 ? 0 : -1;
}

int vfs_cd(const char *path) {
    if (!path || !*path || strcmp(path, "/") == 0) {
        if (iso9660_is_ready()) {
            iso9660_change_directory("/");
        }
        vfs_set_cwd("/");
        return 0;
    }
    if (strcmp(path, ".") == 0) return 0;
    if (strcmp(path, "..") == 0 || strcmp(path, "../") == 0) {
        int last_slash = -1;
        for (int i = 0; vfs_cwd[i]; i++) {
            if (vfs_cwd[i] == '/') last_slash = i;
        }
        if (last_slash <= 0) {
            vfs_set_cwd("/");
        } else {
            vfs_cwd[last_slash] = '\0';
        }
        const char *cdrom_sub = "";
        if (vfs_is_cdrom_path(vfs_cwd, &cdrom_sub) && iso9660_is_ready()) {
            iso9660_change_directory(cdrom_sub);
        }
        return 0;
    }

    char resolved_path[160];
    const char *target = vfs_resolve_path(path, resolved_path, sizeof(resolved_path));
    if (!target) {
        print("cd: path too long.\n", 0x0C);
        return -1;
    }

    const char *subpath = "";
    if (vfs_is_cdrom_path(target, &subpath)) {
        if (!iso9660_is_ready()) {
            print("cd: /media/cdrom unavailable (no ISO9660).\n", 0x0C);
            return -1;
        }
        if (iso9660_change_directory(subpath) <= 0) {
            print("cd: directory not found.\n", 0x0C);
            return -1;
        }
        if (!vfs_set_cwd(target)) {
            print("cd: path too long.\n", 0x0C);
            return -1;
        }
        return 0;
    }

    if (iso9660_is_ready() && iso9660_change_directory(target) > 0) {
        if (!vfs_set_cwd(target)) {
            print("cd: path too long.\n", 0x0C);
            return -1;
        }
        return 0;
    }

    print("cd: directory not found.\n", 0x0C);
    return -1;

    if (vfs_is_disk_path(target, &subpath)) {
        if (*subpath) {
            print("cd: directory not found.\n", 0x0C);
            return -1;
        }
        if (!ata_is_present()) {
            print("cd: /mnt/disk unavailable (no ATA).\n", 0x0C);
            return -1;
        }
        vfs_set_cwd("/mnt/disk");
        return 0;
    }

    if (vfs_is_ram_path(target, &subpath)) {
        if (*subpath && !ramfs_is_directory(subpath)) {
            print("cd: directory not found.\n", 0x0C);
            return -1;
        }
        if (!vfs_set_cwd(target)) {
            print("cd: path too long.\n", 0x0C);
            return -1;
        }
        return 0;
    }

    print("cd: directory not found.\n", 0x0C);
    return -1;
}

void vfs_pwd(void) {
    print(vfs_cwd, 0x0F);
    print("\n", 0x07);
}

const char *vfs_get_cwd(void) {
    return vfs_cwd;
}

int vfs_ls(const char *path) {
    char resolved_path[160];
    const char *target = vfs_resolve_path(path, resolved_path, sizeof(resolved_path));
    if (!target) {
        print("ls: path too long.\n", 0x0C);
        return -1;
    }
    const char *sub = "";
    if (vfs_is_disk_path(target, &sub)) {
        return diskfs_ls();
    }
    if (vfs_is_ram_path(target, &sub)) {
        if (ramfs_ls_directory(sub) == 0) return 0;
        print("ls: directory not found.\n", 0x0C);
        return -1;
    }
    if (vfs_is_cdrom_path(target, &sub)) {
        target = sub;
    }
    if (!iso9660_is_ready()) {
        print("ls: ISO9660 unavailable.\n", 0x0C);
        return -1;
    }
    return iso9660_list_directory(target, vfs_iso_print, 0);
}

int vfs_cat(const char *path) {
    char resolved_path[160];
    path = vfs_resolve_path(path, resolved_path, sizeof(resolved_path));
    if (!path) {
        print("cat: path too long.\n", 0x0C);
        return -1;
    }
    const char *sub = "";
    if (vfs_is_disk_path(path, &sub)) {
        if (!*sub || diskfs_read(sub) != 0) {
            print("cat: file not found in /mnt/disk.\n", 0x0C);
            return -1;
        }
        return 0;
    }
    if (vfs_is_ram_path(path, &sub)) {
        if (!*sub || ramfs_read(sub) != 0) {
            print("cat: file not found.\n", 0x0C);
            return -1;
        }
        return 0;
    }
    if (vfs_is_cdrom_path(path, &sub)) {
        path = sub;
    }
    Iso9660Entry entry;
    if (!iso9660_is_ready() || iso9660_find_file(path, &entry) <= 0 || (entry.flags & 0x02)) {
        print("cat: file not found.\n", 0x0C);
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

static int vfs_find_file(const char *path, Iso9660Entry *entry) {
    char resolved_path[160];
    const char *target = vfs_resolve_path(path, resolved_path, sizeof(resolved_path));
    if (!target || !entry) return -1;

    const char *subpath = "";
    if (vfs_is_ram_path(target, &subpath)) return -2;
    if (vfs_is_cdrom_path(target, &subpath)) target = subpath;
    if (!iso9660_is_ready() || iso9660_find_file(target, entry) <= 0 ||
        (entry->flags & 0x02)) {
        return -1;
    }
    return 0;
}

int vfs_get_file_size(const char *path, unsigned int *size) {
    if (!size) return -1;
    char resolved_path[160];
    const char *target = vfs_resolve_path(path, resolved_path, sizeof(resolved_path));
    if (!target) return -1;

    const char *subpath = "";
    if (vfs_is_ram_path(target, &subpath)) return ramfs_file_size(subpath, size);
    Iso9660Entry entry;
    if (vfs_find_file(target, &entry) != 0) return -1;
    *size = entry.size;
    return 0;
}

int vfs_read_file_at(const char *path, unsigned int offset, unsigned char *buffer,
                     unsigned int length) {
    if (!buffer && length) return -1;
    char resolved_path[160];
    const char *target = vfs_resolve_path(path, resolved_path, sizeof(resolved_path));
    if (!target) return -1;

    const char *subpath = "";
    if (vfs_is_ram_path(target, &subpath))
        return ramfs_read_bytes(subpath, offset, buffer, length);

    Iso9660Entry entry;
    if (vfs_find_file(target, &entry) != 0 || offset > entry.size ||
        length > entry.size - offset) {
        return -1;
    }
    return iso9660_read_file(&entry, offset, buffer, length) == (int)length ? 0 : -1;
}
