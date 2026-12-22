#include <arch/cpu.h>
#include <arch/sysrecurses.h>
#include <drivers/fb.h>
#include <drivers/screen.h>
#include <lib/functions.h>

char command_buffer[80];
int buffer_idx = 0;

static char *capture_buf = 0;
static unsigned int capture_cap = 0;
static unsigned int *capture_len = 0;

void print_set_capture(char *buf, unsigned int capacity, unsigned int *out_len) {
    capture_buf = buf;
    capture_cap = capacity;
    capture_len = out_len;
    if (capture_len) *capture_len = 0;
    if (capture_buf && capture_cap > 0) capture_buf[0] = '\0';
}

void beep(int duracion_ms) {
    unsigned int div = 1193180 / 750;
    outb(0x43, 0xB6);
    outb(0x42, (unsigned char)(div));
    outb(0x42, (unsigned char)(div >> 8));
    unsigned char tmp = inb(0x61);
    if (!(tmp & 3)) {
        outb(0x61, tmp | 3);
    }
    for (int i = 0; i < duracion_ms * 64; i++) {
        while ((inb(0x61) & 0x10) == 0);
        while ((inb(0x61) & 0x10) != 0);
    }
    outb(0x61, inb(0x61) & 0xFC);
}

void clear_screen(void) {
    if (fb_is_active()) {
        fb_clear(0x07);
    } else {
        for (int i = 0; i < 80 * 25 * 2; i += 2) {
            video_memory[i] = ' ';
            video_memory[i + 1] = 0x07;
        }
    }
    term_x = 0;
    term_y = 0;
    update_cursor();
}

int strcmp(const char *s1, const char *s2) {
    while (*s1 && (*s1 == *s2)) {
        s1++;
        s2++;
    }
    return *(unsigned char *)s1 - *(unsigned char *)s2;
}

int strncmp(const char *s1, const char *s2, int n) {
    while (n > 0 && *s1 && (*s1 == *s2)) {
        s1++;
        s2++;
        n--;
    }
    if (n == 0) return 0;
    return *(unsigned char *)s1 - *(unsigned char *)s2;
}

void put_char(char c, unsigned char color) {
    if (capture_buf && capture_len && capture_cap > 0) {
        if (*capture_len < capture_cap - 1) {
            capture_buf[(*capture_len)++] = c;
            capture_buf[*capture_len] = '\0';
        }
        return;
    }
    if (c == '\n') {
        term_x = 0;
        term_y++;
    } else {
        if (term_x >= 80) {
            term_x = 0;
            term_y++;
        }
        if (fb_is_active()) {
            fb_put_cell(term_x, term_y, c, color);
        } else {
            int index = (term_y * 80 + term_x) * 2;
            video_memory[index] = c;
            video_memory[index + 1] = color;
        }
        term_x++;
        if (term_x >= 80) {
            term_x = 0;
            term_y++;
        }
    }
    scroll();
    update_cursor();
}

void print(const char *str, unsigned char color) {
    for (int i = 0; str[i] != '\0'; i++) {
        put_char(str[i], color);
    }
}

void halt(void) {
    while (1) {
        asm volatile("hlt");
    }
}

void *memset(void *destination, int value, size_t count) {
    unsigned char *bytes = (unsigned char *)destination;
    for (size_t i = 0; i < count; i++) {
        bytes[i] = (unsigned char)value;
    }
    return destination;
}

void strcpy(char *dest, const char *src) {
    while ((*dest++ = *src++));
}

void trim(char *str) {
    int start = 0;
    while (str[start] == ' ') start++;

    int end = 0;
    while (str[end] != '\0') end++;
    end--;

    while (end >= start && str[end] == ' ') end--;

    int i = 0;
    for (i = 0; start <= end; i++, start++) {
        str[i] = str[start];
    }
    str[i] = '\0';
}
