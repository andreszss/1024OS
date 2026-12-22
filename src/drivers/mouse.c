#include <arch/cpu.h>
#include <drivers/mouse.h>

static volatile int mouse_x = 160;
static volatile int mouse_y = 100;
static volatile unsigned char mouse_buttons = 0;
static unsigned char mouse_cycle = 0;
static unsigned char mouse_packet[3];

static void mouse_wait(int type) {
    unsigned int timeout = 100000;
    if (type == 0) {
        while (timeout-- && !(inb(0x64) & 1));
    } else {
        while (timeout-- && (inb(0x64) & 2));
    }
}

static void mouse_write(unsigned char data) {
    mouse_wait(1);
    outb(0x64, 0xD4);
    mouse_wait(1);
    outb(0x60, data);
}

static unsigned char mouse_read(void) {
    mouse_wait(0);
    return inb(0x60);
}

void mouse_init(void) {
    mouse_wait(1);
    outb(0x64, 0xA8); /* Enable auxiliary device */
    mouse_wait(1);
    outb(0x64, 0x20); /* Get compaq status byte */
    mouse_wait(0);
    unsigned char status = (unsigned char)(inb(0x60) | 2);
    mouse_wait(1);
    outb(0x64, 0x60);
    mouse_wait(1);
    outb(0x60, status);

    mouse_write(0xF6); /* Set defaults */
    (void)mouse_read();
    mouse_write(0xF4); /* Enable data reporting */
    (void)mouse_read();

    /* Unmask IRQ2 (cascade) on master PIC and IRQ12 on slave PIC */
    outb(0x21, inb(0x21) & ~(1 << 2));
    outb(0xA1, inb(0xA1) & ~(1 << 4));
}

void mouse_irq_handler(void) {
    unsigned char data = inb(0x60);
    if (mouse_cycle == 0 && !(data & 0x08)) {
        outb(0xA0, 0x20);
        outb(0x20, 0x20);
        return;
    }
    mouse_packet[mouse_cycle++] = data;
    if (mouse_cycle == 3) {
        mouse_cycle = 0;
        mouse_buttons = (unsigned char)(mouse_packet[0] & 0x07);
        if (mouse_packet[0] & 0xC0) {
            outb(0xA0, 0x20);
            outb(0x20, 0x20);
            return;
        }
        int delta_x = mouse_packet[1];
        int delta_y = mouse_packet[2];
        if (mouse_packet[0] & 0x10) delta_x -= 256;
        if (mouse_packet[0] & 0x20) delta_y -= 256;
        int nx = mouse_x + delta_x;
        int ny = mouse_y - delta_y;
        if (nx < 0) nx = 0;
        if (nx > 319) nx = 319;
        if (ny < 0) ny = 0;
        if (ny > 199) ny = 199;
        mouse_x = nx;
        mouse_y = ny;
    }
    outb(0xA0, 0x20);
    outb(0x20, 0x20);
}

void mouse_get_state(int *x, int *y, unsigned char *buttons) {
    if (x) *x = mouse_x;
    if (y) *y = mouse_y;
    if (buttons) *buttons = mouse_buttons;
}
