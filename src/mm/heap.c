#include <mm/heap.h>
#include <mm/memory.h>

#define HEAP_ALIGNMENT 8u
#define HEAP_PAGE_MAGIC 0x48454150u
#define HEAP_LARGE_MAGIC 0x484C4152u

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

typedef struct LargeAllocation {
    unsigned int magic;
    unsigned int frame_count;
    struct LargeAllocation *previous;
    struct LargeAllocation *next;
} LargeAllocation;

static HeapPage *heap_pages;
static LargeAllocation *large_allocations;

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
    if (!size || !has_usable_memory_info()) return 0;
    unsigned int small_allocation_limit =
        PAGE_SIZE - heap_align_size(sizeof(HeapPage)) - sizeof(HeapBlock);

    if (size <= small_allocation_limit) {
        size = heap_align_size(size);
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

    unsigned long long required_bytes = (unsigned long long)size + sizeof(LargeAllocation);
    unsigned int frame_count = (unsigned int)((required_bytes + PAGE_SIZE - 1) / PAGE_SIZE);
    unsigned int address = allocate_contiguous_frames(frame_count);
    if (!address) return 0;

    LargeAllocation *allocation = (LargeAllocation *)address;
    allocation->magic = HEAP_LARGE_MAGIC;
    allocation->frame_count = frame_count;
    allocation->previous = 0;
    allocation->next = large_allocations;
    if (large_allocations) large_allocations->previous = allocation;
    large_allocations = allocation;
    return allocation + 1;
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

                if (previous)
                    previous->next = next;
                else
                    heap_pages = next;
                if (next) next->previous = previous;

                if (!free_physical_frame(page_address)) {
                    page->previous = previous;
                    page->next = next;
                    if (previous)
                        previous->next = page;
                    else
                        heap_pages = page;
                    if (next) next->previous = page;
                    return 0;
                }
            }

            return 1;
        }
    }

    for (LargeAllocation *allocation = large_allocations; allocation;
         allocation = allocation->next) {
        if ((void *)(allocation + 1) != pointer) continue;
        if (allocation->magic != HEAP_LARGE_MAGIC) return 0;

        LargeAllocation *previous = allocation->previous;
        LargeAllocation *next = allocation->next;
        unsigned int address = (unsigned int)(unsigned long)allocation;
        unsigned int frame_count = allocation->frame_count;
        if (previous)
            previous->next = next;
        else
            large_allocations = next;
        if (next) next->previous = previous;

        if (!free_contiguous_frames(address, frame_count)) {
            allocation->previous = previous;
            allocation->next = next;
            if (previous)
                previous->next = allocation;
            else
                large_allocations = allocation;
            if (next) next->previous = allocation;
            return 0;
        }
        return 1;
    }

    return 0;
}
