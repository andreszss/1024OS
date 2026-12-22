#ifndef VFS_H
#define VFS_H

typedef void (*VfsEntryVisitor)(const char *name, int is_dir, void *context);

void vfs_init(void);
int vfs_is_ram_path(const char *path, const char **subpath);
int vfs_is_cdrom_path(const char *path, const char **subpath);
int vfs_is_disk_path(const char *path, const char **subpath);
int vfs_ls(const char *path);
int vfs_cat(const char *path);
int vfs_get_file_size(const char *path, unsigned int *size);
int vfs_read_file_at(const char *path, unsigned int offset, unsigned char *buffer,
                     unsigned int length);
int vfs_visit_directory(const char *path, VfsEntryVisitor visitor, void *context);
int vfs_resolve_ramfs_path(const char *path, char *buffer, unsigned int capacity);
int vfs_cd(const char *path);
void vfs_pwd(void);
const char *vfs_get_cwd(void);

#endif
