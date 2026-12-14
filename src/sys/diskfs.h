#ifndef DISKFS_H
#define DISKFS_H

typedef void (*DiskfsEntryVisitor)(const char *name, void *context);

int diskfs_format(void);
int diskfs_ls(void);
int diskfs_visit_entries(DiskfsEntryVisitor visitor, void *context);
int diskfs_read(const char *name);
int diskfs_write(const char *name, const char *data);

#endif
