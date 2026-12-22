#include <arch/cpu.h>
#include <arch/sysrecurses.h>
#include <drivers/fb.h>
#include <drivers/screen.h>

void update_cursor(void) {
    if (fb_is_active()) {
        fb_update_cursor(term_x, term_y);
        return;
    }
    unsigned short pos = term_y * 80 + term_x;
    outb(0x3D4, 0x0F);
    outb(0x3D5, (unsigned char)(pos & 0xFF));
    outb(0x3D4, 0x0E);
    outb(0x3D5, (unsigned char)((pos >> 8) & 0xFF));
}

void sleep(int ms) {
    for (int i = 0; i < ms; i++) {
        outb(0x43, 0x00);
        (void)inb(0x40);
        (void)inb(0x40);
    }
}

void scroll(void) {
    if (term_y >= 25) {
        if (fb_is_active()) {
            fb_scroll();
            term_y = 24;
            return;
        }
        for (int i = 0; i < 80 * 24 * 2; i++) {
            video_memory[i] = video_memory[i + 160];
        }

        for (int i = 80 * 24 * 2; i < 80 * 25 * 2; i += 2) {
            video_memory[i] = ' ';
            video_memory[i + 1] = 0x07;
        }

        term_y = 24;
    }
}
