#include <arch/cpu.h>
#include <drivers/serial.h>
#include <lib/functions.h>

#define KLOG_BUFFER_SIZE 4096

static int serial_ready;
static char klog_buffer[KLOG_BUFFER_SIZE];
static unsigned int klog_head;
static unsigned int klog_count;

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

void klog_write(const char *text) {
    while (*text) {
        char c = *text++;
        klog_buffer[klog_head] = c;
        klog_head = (klog_head + 1) % KLOG_BUFFER_SIZE;
        if (klog_count < KLOG_BUFFER_SIZE) {
            klog_count++;
        }
        serial_write_char(c);
    }
}

void klog_dump(void) {
    if (klog_count == 0) {
        print("(kernel log empty)\n", 0x07);
        return;
    }

    unsigned int start = (klog_head + KLOG_BUFFER_SIZE - klog_count) % KLOG_BUFFER_SIZE;
    for (unsigned int i = 0; i < klog_count; i++) {
        unsigned int idx = (start + i) % KLOG_BUFFER_SIZE;
        put_char(klog_buffer[idx], 0x07);
    }
}
