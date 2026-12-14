#ifndef ELF_H
#define ELF_H

int elf_validate(const unsigned char *image, unsigned int size);
int elf_load_and_run(const unsigned char *image, unsigned int size);

#endif
