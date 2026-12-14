#ifndef ISO9660_H
#define ISO9660_H

#define ISO9660_BLOCK_SIZE 2048u
#define ISO9660_COMPONENT_SIZE 80u

typedef struct {
    unsigned int extent_lba;
    unsigned int size;
    unsigned char flags;
    char name[256];
} Iso9660Entry;

typedef void (*Iso9660EntryVisitor)(const Iso9660Entry *entry, void *context);

int iso9660_initialize(void);
int iso9660_is_ready(void);
int iso9660_change_directory(const char *path);
int iso9660_get_current_path(char *buffer, unsigned int capacity);
int iso9660_list_directory(const char *path, Iso9660EntryVisitor visitor,
                           void *context);
int iso9660_find_file(const char *path, Iso9660Entry *entry);
int iso9660_read_file(const Iso9660Entry *entry, unsigned int offset,
                      unsigned char *buffer, unsigned int capacity);

#endif
