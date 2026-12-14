#include <stdio.h>
#include <stdlib.h>
#include <assert.h>

/* Host stubs for kernel functions used by ramfs.c */
void *kmalloc(unsigned int size) { return malloc(size); }
int kfree(void *ptr) { free(ptr); return 0; }
void print(const char *str, unsigned char color) { (void)str; (void)color; }
int strcmp(const char *s1, const char *s2) {
    while (*s1 && (*s1 == *s2)) { s1++; s2++; }
    return *(const unsigned char *)s1 - *(const unsigned char *)s2;
}

#include "../src/sys/ramfs.c"

int main(void) {
    ramfs_init();
    assert(ramfs_touch("hello.txt") == 0);
    assert(ramfs_touch("hello.txt") == -1); /* duplicate */
    assert(ramfs_mkdir("docs") == 0);
    assert(ramfs_write("hello.txt", "1024OS!") == 0);
    assert(ramfs_read("hello.txt") == 0);
    assert(ramfs_read("missing.txt") == -1);
    assert(ramfs_rm("hello.txt") == 0);
    assert(ramfs_read("hello.txt") == -1);
    assert(ramfs_rm("docs") == 0);
    printf("All host unit tests passed!\n");
    return 0;
}
