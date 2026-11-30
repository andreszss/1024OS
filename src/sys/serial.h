#ifndef SERIAL_H
#define SERIAL_H

#include <sys/cpu.h>

#define SERIAL_COM1 0x3F8

static int serial_ready;

void serial_initialize(void) {
    serial_ready = 0;
    outb(SERIAL_COM1 + 1, 0x00);
    outb(SERIAL_COM1 + 3, 0x80);
    outb(SERIAL_COM1 + 0, 0x01);
    outb(SERIAL_COM1 + 1, 0x00);
    outb(SERIAL_COM1 + 3, 0x03);
    outb(SERIAL_COM1 + 2, 0xC7);
    outb(SERIAL_COM1 + 4, 0x1E);
    outb(SERIAL_COM1 + 0, 0xAE);
    if (inb(SERIAL_COM1 + 0) != 0xAE) return;

    outb(SERIAL_COM1 + 4, 0x0B);
    serial_ready = 1;
}

void serial_write_char(char character) {
    if (!serial_ready) return;

    unsigned int timeout = 100000;
    while (!(inb(SERIAL_COM1 + 5) & 0x20) && timeout) timeout--;
    if (timeout) outb(SERIAL_COM1, (unsigned char)character);
}

void serial_write_string(const char *text) {
    while (*text) serial_write_char(*text++);
}

void serial_write_hex(unsigned int value) {
    static const char digits[] = "0123456789ABCDEF";
    serial_write_string("0x");
    for (int shift = 28; shift >= 0; shift -= 4) {
        serial_write_char(digits[(value >> shift) & 0x0F]);
    }
}

#endif
