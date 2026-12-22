#include <arch/paging.h>
#include <drivers/fb.h>
#include <mm/memory.h>

static unsigned int *page_directory = 0;
static int paging_active = 0;

void paging_init(void) {
    unsigned int pd_phys = allocate_physical_frame();
    if (!pd_phys) return;

    page_directory = (unsigned int *)pd_phys;
    for (unsigned int i = 0; i < 1024; i++) {
        page_directory[i] = 0x00000002; /* supervisor, read/write, not present */
    }

    /* Identity map first 16 MiB (4 page tables * 4 MiB) */
    for (unsigned int pd_idx = 0; pd_idx < 4; pd_idx++) {
        unsigned int pt_phys = allocate_physical_frame();
        if (!pt_phys) return;

        unsigned int *pt = (unsigned int *)pt_phys;
        for (unsigned int pt_idx = 0; pt_idx < 1024; pt_idx++) {
            unsigned int addr = (pd_idx * 1024 + pt_idx) * PAGE_SIZE;
            pt[pt_idx] = addr | 0x07; /* present + read/write + user */
        }
        page_directory[pd_idx] = pt_phys | 0x07;
    }

    fb_map_pages(page_directory);

    asm volatile("mov %0, %%cr3" : : "r"(pd_phys) : "memory");
    unsigned int cr0;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= 0x80000000u;
    asm volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");
    paging_active = 1;
}

int paging_is_enabled(void) {
    return paging_active;
}
