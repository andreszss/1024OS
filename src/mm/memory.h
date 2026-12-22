#ifndef MEMORY_H
#define MEMORY_H

#define PAGE_SIZE 4096u

void memory_init(unsigned int magic, unsigned int info_address);
int has_usable_memory_info(void);
unsigned int get_usable_ram_mb(void);
unsigned int get_used_ram_mb(void);
unsigned int allocate_physical_frame(void);
unsigned int allocate_contiguous_frames(unsigned int count);
int free_contiguous_frames(unsigned int address, unsigned int count);
int free_physical_frame(unsigned int address);
unsigned int get_free_frame_count(void);

#endif
