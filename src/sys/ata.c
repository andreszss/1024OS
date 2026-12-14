#include <sys/ata.h>
#include <sys/cpu.h>

#define ATA_PRIMARY_IO      0x1F0
#define ATA_PRIMARY_CTRL    0x3F6
#define ATA_STATUS_BSY      0x80
#define ATA_STATUS_DRQ      0x08
#define ATA_STATUS_ERR      0x01

static int ata_wait_not_busy(void) {
    unsigned int timeout = 100000;
    while ((inb(ATA_PRIMARY_IO + 7) & ATA_STATUS_BSY) && timeout) {
        timeout--;
    }
    return timeout > 0;
}

static int ata_wait_drq(void) {
    unsigned int timeout = 100000;
    while (timeout) {
        unsigned char st = inb(ATA_PRIMARY_IO + 7);
        if (st & ATA_STATUS_ERR) return 0;
        if (!(st & ATA_STATUS_BSY) && (st & ATA_STATUS_DRQ)) return 1;
        timeout--;
    }
    return 0;
}

int ata_is_present(void) {
    outb(ATA_PRIMARY_IO + 6, 0xA0);
    outb(ATA_PRIMARY_IO + 2, 0);
    outb(ATA_PRIMARY_IO + 3, 0);
    outb(ATA_PRIMARY_IO + 4, 0);
    outb(ATA_PRIMARY_IO + 5, 0);
    outb(ATA_PRIMARY_IO + 7, 0xEC); /* IDENTIFY */
    unsigned char st = inb(ATA_PRIMARY_IO + 7);
    if (st == 0 || st == 0xFF) return 0;
    if (!ata_wait_drq()) return 0;
    for (int i = 0; i < 256; i++) (void)inw(ATA_PRIMARY_IO);
    return 1;
}

int ata_read_sector(unsigned int lba, unsigned char *buffer) {
    if (!ata_wait_not_busy()) return -1;
    outb(ATA_PRIMARY_IO + 6, (unsigned char)(0xE0 | ((lba >> 24) & 0x0F)));
    outb(ATA_PRIMARY_IO + 2, 1);
    outb(ATA_PRIMARY_IO + 3, (unsigned char)(lba & 0xFF));
    outb(ATA_PRIMARY_IO + 4, (unsigned char)((lba >> 8) & 0xFF));
    outb(ATA_PRIMARY_IO + 5, (unsigned char)((lba >> 16) & 0xFF));
    outb(ATA_PRIMARY_IO + 7, 0x20); /* READ SECTORS */

    if (!ata_wait_drq()) return -1;
    unsigned short *words = (unsigned short *)buffer;
    for (int i = 0; i < 256; i++) {
        words[i] = inw(ATA_PRIMARY_IO);
    }
    return 0;
}

int ata_write_sector(unsigned int lba, const unsigned char *buffer) {
    if (!ata_wait_not_busy()) return -1;
    outb(ATA_PRIMARY_IO + 6, (unsigned char)(0xE0 | ((lba >> 24) & 0x0F)));
    outb(ATA_PRIMARY_IO + 2, 1);
    outb(ATA_PRIMARY_IO + 3, (unsigned char)(lba & 0xFF));
    outb(ATA_PRIMARY_IO + 4, (unsigned char)((lba >> 8) & 0xFF));
    outb(ATA_PRIMARY_IO + 5, (unsigned char)((lba >> 16) & 0xFF));
    outb(ATA_PRIMARY_IO + 7, 0x30); /* WRITE SECTORS */

    if (!ata_wait_drq()) return -1;
    const unsigned short *words = (const unsigned short *)buffer;
    for (int i = 0; i < 256; i++) {
        outw(ATA_PRIMARY_IO, words[i]);
    }
    outb(ATA_PRIMARY_IO + 7, 0xE7); /* CACHE FLUSH */
    (void)ata_wait_not_busy();
    return 0;
}
