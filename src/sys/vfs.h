#ifndef VFS_H
#define VFS_H

int vfs_is_ram_path(const char *path, const char **subpath);
int vfs_ls(const char *path);
int vfs_cat(const char *path);

#endif
