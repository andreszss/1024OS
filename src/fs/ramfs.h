#ifndef RAMFS_H
#define RAMFS_H

#define RAMFS_MAX_NODES 32
#define RAMFS_NAME_LEN 48

typedef void (*RamfsEntryVisitor)(const char *name, int is_dir, void *context);

void ramfs_init(void);
int ramfs_touch(const char *name);
int ramfs_mkdir(const char *name);
int ramfs_write(const char *name, const char *data);
int ramfs_read(const char *name);
int ramfs_read_file(const char *name, char *buffer, unsigned int capacity, unsigned int *size);
int ramfs_file_size(const char *name, unsigned int *size);
int ramfs_read_bytes(const char *name, unsigned int offset, unsigned char *buffer,
                     unsigned int length);
int ramfs_rm(const char *name);
void ramfs_ls(void);
int ramfs_ls_directory(const char *path);
int ramfs_is_directory(const char *path);
int ramfs_visit_directory(const char *path, RamfsEntryVisitor visitor, void *context);
void ramfs_visit_entries(RamfsEntryVisitor visitor, void *context);

#endif
