#ifndef RAMFS_H
#define RAMFS_H

#define RAMFS_MAX_NODES 32
#define RAMFS_NAME_LEN 48

void ramfs_init(void);
int ramfs_touch(const char *name);
int ramfs_mkdir(const char *name);
int ramfs_write(const char *name, const char *data);
int ramfs_read(const char *name);
int ramfs_rm(const char *name);
void ramfs_ls(void);

#endif
