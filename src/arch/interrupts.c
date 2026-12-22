#include <arch/cpu.h>
#include <arch/interrupts.h>
#include <drivers/hardware.h>
#include <drivers/keyboard.h>
#include <drivers/serial.h>
#include <kernel/task.h>
#include <lib/functions.h>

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

extern void irq0_stub(void) asm("irq0_stub");
extern void irq1_stub(void) asm("irq1_stub");
extern void irq12_stub(void) asm("irq12_stub");
extern void syscall_stub(void) asm("syscall_stub");
extern void interrupt_halt_stub(void) asm("interrupt_halt_stub");
extern void isr0(void) asm("isr0");
extern void isr1(void) asm("isr1");
extern void isr2(void) asm("isr2");
extern void isr3(void) asm("isr3");
extern void isr4(void) asm("isr4");
extern void isr5(void) asm("isr5");
extern void isr6(void) asm("isr6");
extern void isr7(void) asm("isr7");
extern void isr8(void) asm("isr8");
extern void isr9(void) asm("isr9");
extern void isr10(void) asm("isr10");
extern void isr11(void) asm("isr11");
extern void isr12(void) asm("isr12");
extern void isr13(void) asm("isr13");
extern void isr14(void) asm("isr14");
extern void isr15(void) asm("isr15");
extern void isr16(void) asm("isr16");
extern void isr17(void) asm("isr17");
extern void isr18(void) asm("isr18");
extern void isr19(void) asm("isr19");
extern void isr20(void) asm("isr20");
extern void isr21(void) asm("isr21");
extern void isr22(void) asm("isr22");
extern void isr23(void) asm("isr23");
extern void isr24(void) asm("isr24");
extern void isr25(void) asm("isr25");
extern void isr26(void) asm("isr26");
extern void isr27(void) asm("isr27");
extern void isr28(void) asm("isr28");
extern void isr29(void) asm("isr29");
extern void isr30(void) asm("isr30");
extern void isr31(void) asm("isr31");

static void (*const exception_stubs[32])(void) = {
    isr0,  isr1,  isr2,  isr3,  isr4,  isr5,  isr6,  isr7,  isr8,  isr9,  isr10,
    isr11, isr12, isr13, isr14, isr15, isr16, isr17, isr18, isr19, isr20, isr21,
    isr22, isr23, isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31};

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
    asm volatile("mov %%cs, %0" : "=r"(code_selector));

    for (unsigned int i = 0; i < 256; i++) {
        set_idt_gate(i, interrupt_halt_stub, code_selector);
    }
    for (unsigned int i = 0; i < 32; i++) {
        set_idt_gate(i, exception_stubs[i], code_selector);
    }
    set_idt_gate(IRQ0_VECTOR, irq0_stub, code_selector);
    set_idt_gate(IRQ1_VECTOR, irq1_stub, code_selector);
    set_idt_gate(44, irq12_stub, code_selector);
    set_idt_gate(0x80, syscall_stub, code_selector);

    interrupt_idtr.limit = sizeof(interrupt_idt) - 1;
    interrupt_idtr.base = (unsigned int)(unsigned long)interrupt_idt;
    asm volatile("lidt %0" : : "m"(interrupt_idtr));

    pic_remap();
    pit_initialize();
    keyboard_queue_initialize();
}

unsigned int pit_irq_handler(unsigned int current_esp) asm("pit_irq_handler");
unsigned int pit_irq_handler(unsigned int current_esp) {
    pit_ticks++;
    outb(0x20, 0x20);
    return task_schedule(current_esp);
}

void keyboard_irq_handler(void) asm("keyboard_irq_handler");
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
        asm volatile("hlt");
    }
}

static const char *exception_name(unsigned int vector) {
    switch (vector) {
    case 0:
        return "Division by zero";
    case 1:
        return "Debug";
    case 2:
        return "Non-maskable interrupt";
    case 3:
        return "Breakpoint";
    case 4:
        return "Overflow";
    case 5:
        return "Bound range exceeded";
    case 6:
        return "Invalid opcode";
    case 7:
        return "Device not available";
    case 8:
        return "Double fault";
    case 9:
        return "Coprocessor segment";
    case 10:
        return "Invalid TSS";
    case 11:
        return "Segment not present";
    case 12:
        return "Stack fault";
    case 13:
        return "General protection";
    case 14:
        return "Page fault";
    case 16:
        return "x87 fault";
    case 17:
        return "Alignment check";
    case 18:
        return "Machine check";
    case 19:
        return "SIMD fault";
    case 20:
        return "Virtualization exception";
    case 21:
        return "Control protection";
    case 29:
        return "VMM exception";
    case 30:
        return "Security exception";
    default:
        return "Reserved exception";
    }
}

__attribute__((noreturn)) void exception_handler(unsigned int vector,
                                                 unsigned int error_code) asm("exception_handler");
__attribute__((noreturn)) void exception_handler(unsigned int vector, unsigned int error_code) {
    asm volatile("cli");

    const char *name = exception_name(vector);
    serial_write_string("1024OS PANIC: ");
    serial_write_string(name);
    serial_write_string(" vector=");
    serial_write_hex(vector);
    serial_write_string(" error=");
    serial_write_hex(error_code);
    serial_write_string("\r\n");

    print("\nPANIC: ", 0x4F);
    print(name, 0x4F);
    print("\nVector: ", 0x0F);
    char number[12];
    itoa((int)vector, number);
    print(number, 0x0F);
    print("  Error: ", 0x0F);
    itoa((int)error_code, number);
    print(number, 0x0F);
    print("\nFull log on serial port COM1.\n", 0x0F);

    for (;;) asm volatile("hlt");
}
