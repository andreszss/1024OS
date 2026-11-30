#ifndef HEAP_H
#define HEAP_H

#include <sys/memory.h>

#define HEAP_ALIGNMENT 8u
#define HEAP_PAGE_MAGIC 0x48454150u

typedef struct HeapBlock {
    unsigned int size;
    unsigned int free;
    struct HeapBlock *previous;
    struct HeapBlock *next;
} HeapBlock;

typedef struct HeapPage {
    unsigned int magic;
    struct HeapPage *previous;
    struct HeapPage *next;
    HeapBlock *first_block;
} HeapPage;

static HeapPage *heap_pages;

static unsigned int heap_align_size(unsigned int size) {
    return (size + HEAP_ALIGNMENT - 1) & ~(HEAP_ALIGNMENT - 1);
}

static HeapPage *heap_add_page(void) {
    unsigned int address = allocate_physical_frame();
    if (!address) return 0;

    HeapPage *page = (HeapPage *)address;
    page->magic = HEAP_PAGE_MAGIC;
    page->previous = 0;
    page->next = heap_pages;
    page->first_block = (HeapBlock *)((unsigned char *)page + heap_align_size(sizeof(HeapPage)));
    if (heap_pages) heap_pages->previous = page;
    heap_pages = page;

    HeapBlock *block = page->first_block;
    block->size = PAGE_SIZE - heap_align_size(sizeof(HeapPage)) - sizeof(HeapBlock);
    block->free = 1;
    block->previous = 0;
    block->next = 0;
    return page;
}

void *kmalloc(unsigned int size) {
    if (!size || !has_usable_memory_info() || size > PAGE_SIZE) return 0;
    size = heap_align_size(size);
    if (size > PAGE_SIZE - heap_align_size(sizeof(HeapPage)) - sizeof(HeapBlock)) return 0;

    for (unsigned int attempt = 0; attempt < 2; attempt++) {
        for (HeapPage *page = heap_pages; page; page = page->next) {
            for (HeapBlock *block = page->first_block; block; block = block->next) {
                if (!block->free || block->size < size) continue;

                unsigned int remainder = block->size - size;
                if (remainder >= sizeof(HeapBlock) + HEAP_ALIGNMENT) {
                    HeapBlock *split = (HeapBlock *)((unsigned char *)(block + 1) + size);
                    split->size = remainder - sizeof(HeapBlock);
                    split->free = 1;
                    split->previous = block;
                    split->next = block->next;
                    if (split->next) split->next->previous = split;
                    block->next = split;
                    block->size = size;
                }

                block->free = 0;
                return block + 1;
            }
        }

        if (attempt == 0 && !heap_add_page()) return 0;
    }

    return 0;
}

int kfree(void *pointer) {
    if (!pointer) return 1;

    for (HeapPage *page = heap_pages; page; page = page->next) {
        if (page->magic != HEAP_PAGE_MAGIC) return 0;

        for (HeapBlock *block = page->first_block; block; block = block->next) {
            if ((void *)(block + 1) != pointer) continue;
            if (block->free) return 0;

            block->free = 1;
            if (block->next && block->next->free) {
                HeapBlock *next = block->next;
                block->size += sizeof(HeapBlock) + next->size;
                block->next = next->next;
                if (block->next) block->next->previous = block;
            }
            if (block->previous && block->previous->free) {
                block = block->previous;
                block->size += sizeof(HeapBlock) + block->next->size;
                block->next = block->next->next;
                if (block->next) block->next->previous = block;
            }

            if (block == page->first_block && block->free && !block->next) {
                HeapPage *previous = page->previous;
                HeapPage *next = page->next;
                unsigned int page_address = (unsigned int)(unsigned long)page;

                if (previous) previous->next = next;
                else heap_pages = next;
                if (next) next->previous = previous;

                if (!free_physical_frame(page_address)) {
                    page->previous = previous;
                    page->next = next;
                    if (previous) previous->next = page;
                    else heap_pages = page;
                    if (next) next->previous = page;
                    return 0;
                }
            }

            return 1;
        }
    }

    return 0;
}

#endif
