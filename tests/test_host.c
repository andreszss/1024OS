#include <stdio.h>
#include <stdlib.h>
#include <assert.h>

/* Host stubs for kernel functions used by ramfs.c */
void *kmalloc(unsigned int size) {
    return malloc(size);
}
int kfree(void *ptr) {
    free(ptr);
    return 0;
}
void print(const char *str, unsigned char color) {
    (void)str;
    (void)color;
}
int strcmp(const char *s1, const char *s2) {
    while (*s1 && (*s1 == *s2)) {
        s1++;
        s2++;
    }
    return *(const unsigned char *)s1 - *(const unsigned char *)s2;
}
#define strcpy host_strcpy
void host_strcpy(char *dest, const char *src) {
    while ((*dest++ = *src++));
}

#include "../src/fs/ramfs.c"
#include "../src/lib/variables.c"
#undef strcpy

static int found_test_file;
static int found_test_directory;

typedef struct {
    int found_directory;
    int found_file;
} NestedEntryResults;

static void check_ramfs_entry(const char *name, int is_dir, void *context) {
    (void)context;
    if (strcmp(name, "hello.txt") == 0 && !is_dir) found_test_file = 1;
    if (strcmp(name, "docs") == 0 && is_dir) found_test_directory = 1;
}

static void check_nested_entry(const char *name, int is_dir, void *context) {
    NestedEntryResults *results = (NestedEntryResults *)context;
    if (strcmp(name, "nested") == 0 && is_dir) results->found_directory = 1;
    if (strcmp(name, "note.txt") == 0 && !is_dir) results->found_file = 1;
}

int main(void) {
    ramfs_init();
    assert(ramfs_touch("hello.txt") == 0);
    assert(ramfs_touch("hello.txt") == -1); /* duplicate */
    assert(ramfs_mkdir("docs") == 0);
    assert(ramfs_mkdir("docs/nested") == 0);
    assert(ramfs_touch("docs/nested/note.txt") == 0);
    assert(ramfs_mkdir("missing/child") == -1);
    assert(ramfs_touch("../escape") == -1);
    ramfs_visit_entries(check_ramfs_entry, 0);
    assert(found_test_file);
    assert(found_test_directory);
    NestedEntryResults nested = {0, 0};
    assert(ramfs_visit_directory("docs", check_nested_entry, &nested) == 0);
    assert(nested.found_directory);
    assert(ramfs_write("docs/nested/note.txt", "nested data") == 0);
    char file_contents[32];
    unsigned int file_size = 0;
    assert(ramfs_read_file("docs/nested/note.txt", file_contents, sizeof(file_contents),
                           &file_size) == 0);
    assert(file_size == 11);
    assert(strcmp(file_contents, "nested data") == 0);
    assert(ramfs_read_file("docs/nested/note.txt", file_contents, 4, &file_size) == -1);
    assert(ramfs_visit_directory("docs/nested/", check_nested_entry, &nested) == 0);
    assert(nested.found_file);
    assert(ramfs_rm("docs") == -1);
    assert(ramfs_write("hello.txt", "1024OS!") == 0);
    assert(ramfs_read("hello.txt") == 0);
    assert(ramfs_read("missing.txt") == -1);
    assert(ramfs_rm("docs/nested/note.txt") == 0);
    assert(ramfs_rm("docs/nested") == 0);
    assert(ramfs_rm("hello.txt") == 0);
    assert(ramfs_read("hello.txt") == -1);
    assert(ramfs_rm("docs") == 0);

    char expanded[80];
    assert(set_env_var("PS1", "\\w -> ") == 0);
    assert(strcmp(get_env_var("PS1"), "\\w -> ") == 0);
    assert(set_env_var("PS1", "\\w$ ") == 0);
    assert(strcmp(get_env_var("PS1"), "\\w$ ") == 0);
    expand_variables("export PS1=\\w\\$ ", expanded);
    assert(strcmp(expanded, "export PS1=\\w$ ") == 0);
    assert(set_env_var("", "invalid") == -1);
    char oversized_value[65];
    for (unsigned int i = 0; i < sizeof(oversized_value) - 1; i++) {
        oversized_value[i] = 'x';
    }
    oversized_value[sizeof(oversized_value) - 1] = '\0';
    assert(set_env_var("PS1", oversized_value) == -1);

    printf("All host unit tests passed!\n");
    return 0;
}
