#ifndef VFS_H
#define VFS_H

typedef void (*VfsEntryVisitor)(const char *name, int is_dir, void *context);

int vfs_is_ram_path(const char *path, const char **subpath);
int vfs_ls(const char *path);
int vfs_cat(const char *path);
int vfs_visit_directory(const char *path, VfsEntryVisitor visitor,
                        void *context);
int vfs_resolve_ramfs_path(const char *path, char *buffer,
                           unsigned int capacity);
int vfs_cd(const char *path);
void vfs_pwd(void);
const char *vfs_get_cwd(void);

#endif
