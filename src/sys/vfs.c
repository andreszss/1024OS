#include <sys/vfs.h>
#include <sys/ata.h>
#include <sys/diskfs.h>
#include <sys/functions.h>
#include <sys/iso9660.h>
#include <sys/ramfs.h>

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
    visitor_context->visitor(entry->name, (entry->flags & 0x02) != 0,
                             visitor_context->context);
}

static void vfs_ram_visit(const char *name, int is_dir, void *context) {
    VfsVisitorContext *visitor_context = (VfsVisitorContext *)context;
    visitor_context->visitor(name, is_dir, visitor_context->context);
}

static void vfs_disk_visit(const char *name, void *context) {
    VfsVisitorContext *visitor_context = (VfsVisitorContext *)context;
    visitor_context->visitor(name, 0, visitor_context->context);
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

static const char *vfs_resolve_path(const char *path, char *buffer,
                                    unsigned int capacity) {
    if (!path || !*path || strcmp(path, ".") == 0) return vfs_cwd;
    if (path[0] == '/' ||
        (strcmp(vfs_cwd, "/ram") != 0 && strcmp(vfs_cwd, "/disk") != 0)) {
        return path;
    }

    unsigned int length = 0;
    for (unsigned int i = 0; vfs_cwd[i]; i++) {
        if (length + 1 >= capacity) return 0;
        buffer[length++] = vfs_cwd[i];
    }
    if (length + 1 >= capacity) return 0;
    buffer[length++] = '/';
    for (unsigned int i = 0; path[i]; i++) {
        if (length + 1 >= capacity) return 0;
        buffer[length++] = path[i];
    }
    buffer[length] = '\0';
    return buffer;
}

int vfs_visit_directory(const char *path, VfsEntryVisitor visitor,
                        void *context) {
    if (!visitor) return -1;

    const char *target = (path && *path) ? path : vfs_cwd;
    if (strcmp(target, ".") == 0) target = vfs_cwd;
    if (strcmp(vfs_cwd, "/") == 0 &&
        (strcmp(target, "ram") == 0 || strcmp(target, "ram/") == 0)) {
        target = "/ram";
    } else if (strcmp(vfs_cwd, "/") == 0 &&
               (strcmp(target, "disk") == 0 || strcmp(target, "disk/") == 0)) {
        target = "/disk";
    }
    if (target[0] != '/' &&
        (strcmp(vfs_cwd, "/ram") == 0 || strcmp(vfs_cwd, "/disk") == 0)) {
        return -1;
    }

    VfsVisitorContext visitor_context = {visitor, context};
    if (strcmp(target, "/") == 0) {
        visitor("ram", 1, context);
        if (ata_is_present()) visitor("disk", 1, context);
        if (!iso9660_is_ready()) return 0;
        return iso9660_list_directory("/", vfs_iso_visit, &visitor_context) == 0
                   ? 0 : -1;
    }

    const char *subpath = "";
    if (vfs_is_ram_path(target, &subpath)) {
        if (*subpath) return -1;
        ramfs_visit_entries(vfs_ram_visit, &visitor_context);
        return 0;
    }
    if (strcmp(target, "/disk") == 0 || strcmp(target, "/disk/") == 0) {
        return diskfs_visit_entries(vfs_disk_visit, &visitor_context);
    }
    if ((!path || !*path) && !iso9660_is_ready()) return -1;
    if (!iso9660_is_ready()) return -1;
    return iso9660_list_directory(target, vfs_iso_visit, &visitor_context) == 0
               ? 0 : -1;
}

int vfs_cd(const char *path) {
    if (!path || !*path || strcmp(path, "/") == 0) {
        strcpy(vfs_cwd, "/");
        return 0;
    }
    if (strcmp(path, ".") == 0) return 0;
    if (strcmp(path, "..") == 0) {
        if (strcmp(vfs_cwd, "/ram") == 0 || strcmp(vfs_cwd, "/disk") == 0) {
            strcpy(vfs_cwd, "/");
            return 0;
        }
        if (iso9660_is_ready() && iso9660_change_directory("..") == 0) {
            iso9660_get_current_path(vfs_cwd, sizeof(vfs_cwd));
            return 0;
        }
        strcpy(vfs_cwd, "/");
        return 0;
    }
    if (strcmp(path, "/ram") == 0 || strcmp(path, "/ram/") == 0 ||
        (strcmp(vfs_cwd, "/") == 0 &&
         (strcmp(path, "ram") == 0 || strcmp(path, "ram/") == 0))) {
        strcpy(vfs_cwd, "/ram");
        return 0;
    }
    if (strcmp(path, "/disk") == 0 || strcmp(path, "/disk/") == 0 ||
        (strcmp(vfs_cwd, "/") == 0 &&
         (strcmp(path, "disk") == 0 || strcmp(path, "disk/") == 0))) {
        if (!ata_is_present()) {
            print("cd: /disk no disponible (sin ATA).\n", 0x0C);
            return -1;
        }
        strcpy(vfs_cwd, "/disk");
        return 0;
    }
    if (iso9660_is_ready() && iso9660_change_directory(path) == 0) {
        iso9660_get_current_path(vfs_cwd, sizeof(vfs_cwd));
        return 0;
    }
    print("cd: directorio no encontrado.\n", 0x0C);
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
    const char *target = vfs_resolve_path(path, resolved_path,
                                          sizeof(resolved_path));
    if (!target) {
        print("ls: ruta demasiado larga.\n", 0x0C);
        return -1;
    }
    const char *sub = "";
    if (strcmp(target, "/") == 0) {
        print("  ram/\n", 0x0B);
        if (ata_is_present()) {
            print("  disk/\n", 0x0B);
        }
        if (iso9660_is_ready()) {
            iso9660_list_directory("", vfs_iso_print, 0);
        }
        return 0;
    }
    if (vfs_is_ram_path(target, &sub)) {
        ramfs_ls();
        return 0;
    }
    if (strcmp(target, "/disk") == 0 || strncmp(target, "/disk/", 6) == 0) {
        return diskfs_ls();
    }
    if (!iso9660_is_ready()) {
        print("ls: ISO9660 no disponible (prueba 'ls /ram').\n", 0x0C);
        return -1;
    }
    return iso9660_list_directory(target, vfs_iso_print, 0);
}

int vfs_cat(const char *path) {
    char resolved_path[160];
    path = vfs_resolve_path(path, resolved_path, sizeof(resolved_path));
    if (!path) {
        print("cat: ruta demasiado larga.\n", 0x0C);
        return -1;
    }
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
