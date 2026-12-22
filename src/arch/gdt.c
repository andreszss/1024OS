#include <arch/gdt.h>

typedef struct __attribute__((packed)) {
    unsigned short limit_low;
    unsigned short base_low;
    unsigned char base_mid;
    unsigned char access;
    unsigned char granularity;
    unsigned char base_high;
} GdtEntry;

typedef struct __attribute__((packed)) {
    unsigned short limit;
    unsigned int base;
} GdtPtr;

typedef struct __attribute__((packed)) {
    unsigned int prev_tss;
    unsigned int esp0;
    unsigned int ss0;
    unsigned int unused[23];
} TssEntry;

static GdtEntry gdt[6];
static GdtPtr gdt_ptr;
static TssEntry tss;

static void gdt_set_gate(int idx, unsigned int base, unsigned int limit, unsigned char access,
                         unsigned char gran) {
    gdt[idx].base_low = (unsigned short)(base & 0xFFFF);
    gdt[idx].base_mid = (unsigned char)((base >> 16) & 0xFF);
    gdt[idx].base_high = (unsigned char)((base >> 24) & 0xFF);
    gdt[idx].limit_low = (unsigned short)(limit & 0xFFFF);
    gdt[idx].granularity = (unsigned char)(((limit >> 16) & 0x0F) | (gran & 0xF0));
    gdt[idx].access = access;
}

void gdt_init(void) {
    gdt_ptr.limit = sizeof(gdt) - 1;
    gdt_ptr.base = (unsigned int)&gdt;

    gdt_set_gate(0, 0, 0, 0, 0);                /* Null */
    gdt_set_gate(1, 0, 0xFFFFFFFF, 0x9A, 0xCF); /* Kernel Code 0x08 */
    gdt_set_gate(2, 0, 0xFFFFFFFF, 0x92, 0xCF); /* Kernel Data 0x10 */
    gdt_set_gate(3, 0, 0xFFFFFFFF, 0xFA, 0xCF); /* User Code   0x18 */
    gdt_set_gate(4, 0, 0xFFFFFFFF, 0xF2, 0xCF); /* User Data   0x20 */

    for (unsigned int i = 0; i < sizeof(tss); i++) {
        ((unsigned char *)&tss)[i] = 0;
    }
    tss.ss0 = 0x10;
    tss.esp0 = 0;
    gdt_set_gate(5, (unsigned int)&tss, sizeof(tss) - 1, 0x89, 0x00);

    asm volatile("lgdt %0\n"
                 "mov $0x10, %%ax\n"
                 "mov %%ax, %%ds\n"
                 "mov %%ax, %%es\n"
                 "mov %%ax, %%fs\n"
                 "mov %%ax, %%gs\n"
                 "mov %%ax, %%ss\n"
                 "ljmp $0x08, $1f\n"
                 "1:\n"
                 "mov $0x28, %%ax\n"
                 "ltr %%ax\n"
                 :
                 : "m"(gdt_ptr)
                 : "eax", "memory");
}

void tss_set_kernel_stack(unsigned int esp0) {
    tss.esp0 = esp0;
}

void enter_ring3(void (*entry)(void), unsigned int user_esp) {
    asm volatile("cli\n"
                 "mov $0x23, %%ax\n"
                 "mov %%ax, %%ds\n"
                 "mov %%ax, %%es\n"
                 "mov %%ax, %%fs\n"
                 "mov %%ax, %%gs\n"
                 "pushl $0x23\n"
                 "pushl %0\n"
                 "pushfl\n"
                 "popl %%eax\n"
                 "orl $0x200, %%eax\n"
                 "pushl %%eax\n"
                 "pushl $0x1B\n"
                 "pushl %1\n"
                 "iret\n"
                 :
                 : "r"(user_esp), "r"(entry)
                 : "eax", "memory");
}
