#ifndef INTERRUPTS_H
#define INTERRUPTS_H

#include <sys/cpu.h>
#include <sys/keyboard.h>

#define IRQ0_VECTOR 32
#define IRQ1_VECTOR 33
#define PIT_FREQUENCY 100

typedef struct __attribute__((packed)) {
    unsigned short offset_low;
    unsigned short selector;
    unsigned char reserved;
    unsigned char attributes;
    unsigned short offset_high;
} IDTGate;

typedef struct __attribute__((packed)) {
    unsigned short limit;
    unsigned int base;
} IDTPointer;

static IDTGate interrupt_idt[256];
static IDTPointer interrupt_idtr;
static volatile unsigned int pit_ticks;

extern void irq0_stub(void);
extern void irq1_stub(void);
extern void interrupt_halt_stub(void);

static void set_idt_gate(unsigned int vector, void (*handler)(void), unsigned short selector) {
    unsigned int address = (unsigned int)(unsigned long)handler;
    interrupt_idt[vector].offset_low = address & 0xFFFF;
    interrupt_idt[vector].selector = selector;
    interrupt_idt[vector].reserved = 0;
    interrupt_idt[vector].attributes = 0x8E;
    interrupt_idt[vector].offset_high = address >> 16;
}

static void io_wait(void) {
    outb(0x80, 0);
}

static void pic_remap(void) {
    outb(0x20, 0x11);
    io_wait();
    outb(0xA0, 0x11);
    io_wait();
    outb(0x21, IRQ0_VECTOR);
    io_wait();
    outb(0xA1, IRQ0_VECTOR + 8);
    io_wait();
    outb(0x21, 0x04);
    io_wait();
    outb(0xA1, 0x02);
    io_wait();
    outb(0x21, 0x01);
    io_wait();
    outb(0xA1, 0x01);
    io_wait();
    outb(0x21, 0xFC);
    outb(0xA1, 0xFF);
}

static void pit_initialize(void) {
    unsigned short divisor = 1193182u / PIT_FREQUENCY;
    outb(0x43, 0x36);
    outb(0x40, (unsigned char)(divisor & 0xFF));
    outb(0x40, (unsigned char)(divisor >> 8));
}

void interrupts_initialize(void) {
    unsigned short code_selector;
    asm volatile ("mov %%cs, %0" : "=r"(code_selector));

    for (unsigned int i = 0; i < 256; i++) {
        set_idt_gate(i, interrupt_halt_stub, code_selector);
    }
    set_idt_gate(IRQ0_VECTOR, irq0_stub, code_selector);
    set_idt_gate(IRQ1_VECTOR, irq1_stub, code_selector);

    interrupt_idtr.limit = sizeof(interrupt_idt) - 1;
    interrupt_idtr.base = (unsigned int)(unsigned long)interrupt_idt;
    asm volatile ("lidt %0" : : "m"(interrupt_idtr));

    pic_remap();
    pit_initialize();
    keyboard_queue_initialize();
}

void pit_irq_handler(void) {
    pit_ticks++;
    outb(0x20, 0x20);
}

void keyboard_irq_handler(void) {
    keyboard_queue_push(inb(0x60));
    outb(0x20, 0x20);
}

unsigned int pit_get_ticks(void) {
    return pit_ticks;
}

void pit_sleep_ms(unsigned int milliseconds) {
    unsigned int ticks = (milliseconds * PIT_FREQUENCY + 999) / 1000;
    if (ticks == 0) ticks = 1;
    unsigned int start = pit_get_ticks();
    while ((unsigned int)(pit_get_ticks() - start) < ticks) {
        asm volatile ("hlt");
    }
}

#endif
