#include <sys/diskfs.h>
#include <sys/ata.h>
#include <sys/functions.h>

#define DISKFS_DIR_LBA   1
#define DISKFS_DATA_LBA  2
#define DISKFS_MAX_FILES 8
#define DISKFS_MAGIC     0x31303234u

typedef struct __attribute__((packed)) {
    unsigned int magic;
    unsigned int used;
    unsigned int size;
    unsigned int lba;
    char name[48];
} DiskfsEntry; /* 64 bytes * 8 = 512 bytes */

static int diskfs_load_dir(DiskfsEntry *entries) {
    if (!ata_is_present()) return -1;
    return ata_read_sector(DISKFS_DIR_LBA, (unsigned char *)entries);
}

static int diskfs_save_dir(const DiskfsEntry *entries) {
    if (!ata_is_present()) return -1;
    return ata_write_sector(DISKFS_DIR_LBA, (const unsigned char *)entries);
}

int diskfs_format(void) {
    DiskfsEntry entries[DISKFS_MAX_FILES];
    for (int i = 0; i < DISKFS_MAX_FILES; i++) {
        entries[i].magic = DISKFS_MAGIC;
        entries[i].used = 0;
        entries[i].size = 0;
        entries[i].lba = (unsigned int)(DISKFS_DATA_LBA + i);
        for (int j = 0; j < 48; j++) entries[i].name[j] = 0;
    }
    return diskfs_save_dir(entries);
}

int diskfs_ls(void) {
    DiskfsEntry entries[DISKFS_MAX_FILES];
    if (diskfs_load_dir(entries) != 0) {
        print("diskfs: ATA no disponible.\n", 0x0C);
        return -1;
    }
    if (entries[0].magic != DISKFS_MAGIC) {
        print("diskfs: sin formato (usa 'mkfs.disk').\n", 0x0E);
        return -1;
    }
    int count = 0;
    for (int i = 0; i < DISKFS_MAX_FILES; i++) {
        if (!entries[i].used) continue;
        print("  ", 0x07);
        print(entries[i].name, 0x0F);
        print("\n", 0x07);
        count++;
    }
    if (count == 0) print("(/mnt/disk vacio)\n", 0x07);
    return 0;
}

int diskfs_visit_entries(DiskfsEntryVisitor visitor, void *context) {
    DiskfsEntry entries[DISKFS_MAX_FILES];
    if (!visitor || diskfs_load_dir(entries) != 0 ||
        entries[0].magic != DISKFS_MAGIC) return -1;
    for (int i = 0; i < DISKFS_MAX_FILES; i++) {
        if (entries[i].used) visitor(entries[i].name, context);
    }
    return 0;
}

int diskfs_read(const char *name) {
    DiskfsEntry entries[DISKFS_MAX_FILES];
    if (diskfs_load_dir(entries) != 0 || entries[0].magic != DISKFS_MAGIC) return -1;
    for (int i = 0; i < DISKFS_MAX_FILES; i++) {
        if (entries[i].used && strcmp(entries[i].name, name) == 0) {
            unsigned char sec[512];
            if (ata_read_sector(entries[i].lba, sec) != 0) return -1;
            for (unsigned int j = 0; j < entries[i].size && j < 512; j++) {
                put_char((char)sec[j], 0x0F);
            }
            print("\n", 0x07);
            return 0;
        }
    }
    return -1;
}

int diskfs_write(const char *name, const char *data) {
    DiskfsEntry entries[DISKFS_MAX_FILES];
    if (diskfs_load_dir(entries) != 0 || entries[0].magic != DISKFS_MAGIC) return -1;
    int slot = -1;
    for (int i = 0; i < DISKFS_MAX_FILES; i++) {
        if (entries[i].used && strcmp(entries[i].name, name) == 0) {
            slot = i;
            break;
        }
        if (!entries[i].used && slot < 0) slot = i;
    }
    if (slot < 0) return -1;

    unsigned char sec[512];
    unsigned int len = 0;
    while (data[len] && len < 511) {
        sec[len] = (unsigned char)data[len];
        len++;
    }
    for (unsigned int j = len; j < 512; j++) sec[j] = 0;

    if (ata_write_sector(entries[slot].lba, sec) != 0) return -1;
    entries[slot].used = 1;
    entries[slot].size = len;
    int nlen = 0;
    while (name[nlen] && nlen < 47) {
        entries[slot].name[nlen] = name[nlen];
        nlen++;
    }
    entries[slot].name[nlen] = '\0';
    return diskfs_save_dir(entries);
}
