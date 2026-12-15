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

static int vfs_path_is_under(const char *path, const char *mount) {
    if (!path || !mount) return 0;
    unsigned int length = 0;
    while (mount[length]) length++;
    for (unsigned int i = 0; i < length; i++) {
        if (path[i] != mount[i]) return 0;
    }
    return path[length] == '\0' || path[length] == '/';
}

static int vfs_copy_path(char *destination, unsigned int capacity,
                         const char *source) {
    unsigned int length = 0;
    while (source[length]) {
        if (length + 1 >= capacity) return 0;
        destination[length] = source[length];
        length++;
    }
    destination[length] = '\0';
    return 1;
}

static const char *vfs_resolve_path(const char *path, char *buffer,
                                    unsigned int capacity) {
    if (!path || !*path || strcmp(path, ".") == 0) return vfs_cwd;
    if (path[0] == '/') return path;
    if (!vfs_path_is_under(vfs_cwd, "/ram") &&
        !vfs_path_is_under(vfs_cwd, "/disk")) return path;

    if (!vfs_copy_path(buffer, capacity, vfs_cwd)) return 0;
    unsigned int length = 0;
    while (buffer[length]) length++;
    if (length + 1 >= capacity) return 0;
    buffer[length++] = '/';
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

int vfs_resolve_ramfs_path(const char *path, char *buffer,
                           unsigned int capacity) {
    if (!path || !*path || !buffer || !capacity) return -1;

    char resolved_path[160];
    const char *target = path;
    if (path[0] != '/' && vfs_path_is_under(vfs_cwd, "/ram")) {
        target = vfs_resolve_path(path, resolved_path, sizeof(resolved_path));
        if (!target) return -1;
    } else if (path[0] != '/' && vfs_path_is_under(vfs_cwd, "/disk")) {
        return -1;
    }

    const char *subpath = target;
    if (vfs_is_ram_path(target, &subpath)) {
        if (!vfs_copy_path(buffer, capacity, subpath)) return -1;
        return 0;
    }
    if (target[0] == '/') return -1;
    return vfs_copy_path(buffer, capacity, target) ? 0 : -1;
}

int vfs_visit_directory(const char *path, VfsEntryVisitor visitor,
                        void *context) {
    if (!visitor) return -1;

    char resolved_path[160];
    const char *target = vfs_resolve_path(path, resolved_path,
                                          sizeof(resolved_path));
    if (!target) return -1;
    if (strcmp(vfs_cwd, "/") == 0 &&
        (strcmp(target, "ram") == 0 || strcmp(target, "ram/") == 0)) {
        target = "/ram";
    } else if (strcmp(vfs_cwd, "/") == 0 &&
               (strcmp(target, "disk") == 0 || strcmp(target, "disk/") == 0)) {
        target = "/disk";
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
        return ramfs_visit_directory(subpath, vfs_ram_visit,
                                     &visitor_context);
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
        if (iso9660_is_ready() && iso9660_change_directory("/") <= 0) {
            print("cd: no se pudo volver a la raiz.\n", 0x0C);
            return -1;
        }
        vfs_set_cwd("/");
        return 0;
    }
    if (strcmp(path, ".") == 0) return 0;
    if (strcmp(path, "..") == 0 || strcmp(path, "../") == 0) {
        if (vfs_path_is_under(vfs_cwd, "/ram") ||
            vfs_path_is_under(vfs_cwd, "/disk")) {
            int last_slash = -1;
            for (int i = 0; vfs_cwd[i]; i++) {
                if (vfs_cwd[i] == '/') last_slash = i;
            }
            if (last_slash <= 0) {
                vfs_set_cwd("/");
            } else {
                vfs_cwd[last_slash] = '\0';
            }
            return 0;
        }
        if (iso9660_is_ready() && iso9660_change_directory("..") > 0) {
            char current_path[sizeof(vfs_cwd)];
            if (!iso9660_get_current_path(current_path, sizeof(current_path)) ||
                !vfs_set_cwd(current_path)) return -1;
            return 0;
        }
        vfs_set_cwd("/");
        return 0;
    }

    char resolved_path[160];
    const char *target = vfs_resolve_path(path, resolved_path,
                                          sizeof(resolved_path));
    if (!target) {
        print("cd: ruta demasiado larga.\n", 0x0C);
        return -1;
    }
    if (strcmp(vfs_cwd, "/") == 0 &&
        (strcmp(target, "ram") == 0 || strcmp(target, "ram/") == 0)) {
        target = "/ram";
    } else if (strcmp(vfs_cwd, "/") == 0 &&
               (strcmp(target, "disk") == 0 || strcmp(target, "disk/") == 0)) {
        target = "/disk";
    }
    if (strcmp(target, "/") == 0) {
        if (iso9660_is_ready() && iso9660_change_directory("/") <= 0) {
            print("cd: directorio no encontrado.\n", 0x0C);
            return -1;
        }
        vfs_set_cwd("/");
        return 0;
    }

    const char *subpath = "";
    if (vfs_is_ram_path(target, &subpath)) {
        if (!ramfs_is_directory(subpath)) {
            print("cd: directorio no encontrado.\n", 0x0C);
            return -1;
        }
        if (!vfs_set_cwd(target)) {
            print("cd: ruta demasiado larga.\n", 0x0C);
            return -1;
        }
        return 0;
    }

    if (strcmp(target, "/disk") == 0 || strcmp(target, "/disk/") == 0) {
        if (!ata_is_present()) {
            print("cd: /disk no disponible (sin ATA).\n", 0x0C);
            return -1;
        }
        vfs_set_cwd("/disk");
        return 0;
    }
    if (vfs_path_is_under(target, "/disk")) {
        print("cd: directorio no encontrado.\n", 0x0C);
        return -1;
    }
    if (iso9660_is_ready() && iso9660_change_directory(target) > 0) {
        char current_path[sizeof(vfs_cwd)];
        if (!iso9660_get_current_path(current_path, sizeof(current_path)) ||
            !vfs_set_cwd(current_path)) {
            print("cd: ruta demasiado larga.\n", 0x0C);
            return -1;
        }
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
        if (ramfs_ls_directory(sub) == 0) return 0;
        print("ls: directorio no encontrado en /ram.\n", 0x0C);
        return -1;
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
