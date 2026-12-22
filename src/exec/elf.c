#include <exec/elf.h>

typedef struct __attribute__((packed)) {
    unsigned char e_ident[16];
    unsigned short e_type;
    unsigned short e_machine;
    unsigned int e_version;
    unsigned int e_entry;
    unsigned int e_phoff;
    unsigned int e_shoff;
    unsigned int e_flags;
    unsigned short e_ehsize;
    unsigned short e_phentsize;
    unsigned short e_phnum;
    unsigned short e_shentsize;
    unsigned short e_shnum;
    unsigned short e_shstrndx;
} Elf32Ehdr;

typedef struct __attribute__((packed)) {
    unsigned int p_type;
    unsigned int p_offset;
    unsigned int p_vaddr;
    unsigned int p_paddr;
    unsigned int p_filesz;
    unsigned int p_memsz;
    unsigned int p_flags;
    unsigned int p_align;
} Elf32Phdr;

int elf_validate(const unsigned char *image, unsigned int size) {
    if (!image || size < sizeof(Elf32Ehdr)) return 0;
    const Elf32Ehdr *hdr = (const Elf32Ehdr *)image;
    if (hdr->e_ident[0] != 0x7F || hdr->e_ident[1] != 'E' || hdr->e_ident[2] != 'L' ||
        hdr->e_ident[3] != 'F')
        return 0;
    if (hdr->e_ident[4] != 1) return 0; /* ELFCLASS32 */
    if (hdr->e_type != 2) return 0;     /* ET_EXEC */
    if (hdr->e_machine != 3) return 0;  /* EM_386 */
    return 1;
}

int elf_load_and_run(const unsigned char *image, unsigned int size) {
    if (!elf_validate(image, size)) return -1;
    const Elf32Ehdr *hdr = (const Elf32Ehdr *)image;

    for (unsigned int i = 0; i < hdr->e_phnum; i++) {
        unsigned int ph_off = hdr->e_phoff + i * hdr->e_phentsize;
        if (ph_off + sizeof(Elf32Phdr) > size) return -1;
        const Elf32Phdr *ph = (const Elf32Phdr *)(image + ph_off);
        if (ph->p_type != 1) continue; /* PT_LOAD */
        if (ph->p_offset + ph->p_filesz > size) return -1;

        unsigned char *dst = (unsigned char *)ph->p_vaddr;
        for (unsigned int j = 0; j < ph->p_filesz; j++) {
            dst[j] = image[ph->p_offset + j];
        }
        for (unsigned int j = ph->p_filesz; j < ph->p_memsz; j++) {
            dst[j] = 0;
        }
    }

    int (*entry)(void) = (int (*)(void))hdr->e_entry;
    return entry();
}
