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
#include "../src/lib/png.c"
#include "../src/drivers/desktop_gfx.c"
#undef strcpy

static FramebufferInfo test_framebuffer;
static unsigned char test_framebuffer_memory[640u * 400u * 4u + 8u * 400u];

int fb_get_config(FramebufferInfo *info) {
    if (!info || !test_framebuffer.addr) return 0;
    *info = test_framebuffer;
    return 1;
}

unsigned char fb_font_row(unsigned char character, unsigned char row) {
    (void)character;
    (void)row;
    return 0;
}

void vga_set_palette_entry(unsigned char index, unsigned char red, unsigned char green,
                           unsigned char blue) {
    (void)index;
    (void)red;
    (void)green;
    (void)blue;
}

void vga_fill_rect(int x, int y, int width, int height, unsigned char color) {
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    (void)color;
}

void vga_xor_pixel(int x, int y, unsigned char color) {
    (void)x;
    (void)y;
    (void)color;
}

void vga_draw_string_small(int x, int y, const char *text, unsigned char color) {
    (void)x;
    (void)y;
    (void)text;
    (void)color;
}

void vga_put_pixel(int x, int y, unsigned char color) {
    (void)x;
    (void)y;
    (void)color;
}

static int found_test_file;
static int found_test_directory;
static unsigned char decoded_pixels[24];
static unsigned int decoded_rows;
static unsigned int decoded_channels;
static unsigned int decoded_dynamic_rows;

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

static int png_fixture_read(void *context, unsigned int offset, unsigned char *buffer,
                            unsigned int length) {
    const unsigned char *fixture = (const unsigned char *)context;
    for (unsigned int i = 0; i < length; i++) buffer[i] = fixture[offset + i];
    return 0;
}

static int png_fixture_row(unsigned int row, unsigned int width, unsigned int height,
                           unsigned char color_type, const unsigned char *pixels, void *context) {
    (void)height;
    (void)context;
    assert(color_type == 2 || color_type == 6);
    decoded_channels = color_type == 6 ? 4u : 3u;
    for (unsigned int i = 0; i < width * decoded_channels; i++)
        decoded_pixels[row * width * decoded_channels + i] = pixels[i];
    decoded_rows++;
    return 1;
}

static int png_dynamic_row(unsigned int row, unsigned int width, unsigned int height,
                           unsigned char color_type, const unsigned char *pixels, void *context) {
    (void)context;
    assert(width == 8 && height == 8 && color_type == 2);
    for (unsigned int x = 0; x < width; x++) {
        assert(pixels[x * 3u] == ((x + row) % 4u) * 85u);
        assert(pixels[x * 3u + 1u] == ((x * 2u + row) % 4u) * 85u);
        assert(pixels[x * 3u + 2u] == ((x + row * 2u) % 4u) * 85u);
    }
    decoded_dynamic_rows++;
    return 1;
}

static void test_desktop_framebuffer(void) {
    test_framebuffer.addr = (unsigned long long)(unsigned long)test_framebuffer_memory;
    test_framebuffer.width = 640;
    test_framebuffer.height = 400;
    test_framebuffer.pitch = 640u * 4u;
    test_framebuffer.bpp = 32;
    test_framebuffer.type = 1;
    test_framebuffer.red_pos = 16;
    test_framebuffer.red_size = 8;
    test_framebuffer.green_pos = 8;
    test_framebuffer.green_size = 8;
    test_framebuffer.blue_pos = 0;
    test_framebuffer.blue_size = 8;
    desktop_gfx_init();
    desktop_gfx_fill_rect(0, 0, 1, 1, 15);
    desktop_gfx_present();
    unsigned int *pixels32 = (unsigned int *)test_framebuffer_memory;
    assert(pixels32[0] == 0x00FFFFFFu);
    assert(pixels32[1] == 0x00FFFFFFu);
    assert(pixels32[test_framebuffer.pitch / 4u] == 0x00FFFFFFu);
    desktop_gfx_fill_rect(1, 0, 1, 1, 1);
    desktop_gfx_present();
    assert(pixels32[2] == 0x000000AAu && pixels32[3] == 0x000000AAu);
    pixels32[0] = 0x00123456u;
    desktop_gfx_present();
    assert(pixels32[0] == 0x00123456u);

    for (unsigned int i = 0; i < sizeof(test_framebuffer_memory); i++)
        test_framebuffer_memory[i] = 0xCD;
    test_framebuffer.pitch = 640u * 3u + 8u;
    test_framebuffer.bpp = 24;
    desktop_gfx_init();
    desktop_gfx_fill_rect(0, 0, 1, 1, 1);
    desktop_gfx_present();
    assert(test_framebuffer_memory[0] == 0xAA);
    assert(test_framebuffer_memory[1] == 0x00);
    assert(test_framebuffer_memory[2] == 0x00);
    assert(test_framebuffer_memory[640u * 3u] == 0xCD);
}

int main(void) {
    test_desktop_framebuffer();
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
    unsigned int binary_size = 0;
    unsigned char binary_slice[4];
    assert(ramfs_file_size("docs/nested/note.txt", &binary_size) == 0 && binary_size == 11);
    assert(ramfs_read_bytes("docs/nested/note.txt", 7, binary_slice, sizeof(binary_slice)) == 0);
    assert(binary_slice[0] == 'd' && binary_slice[1] == 'a' && binary_slice[2] == 't' &&
           binary_slice[3] == 'a');
    assert(ramfs_read_bytes("docs/nested/note.txt", 8, binary_slice, sizeof(binary_slice)) == -1);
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

    static const unsigned char rgb_png[] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02,
        0x08, 0x02, 0x00, 0x00, 0x00, 0xFD, 0xD4, 0x9A, 0x73, 0x00, 0x00, 0x00,
        0x12, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xC0,
        0x00, 0xC2, 0x0C, 0xFF, 0x81, 0x00, 0x00, 0x1F, 0xEE, 0x05, 0xFB, 0x0B,
        0xD9, 0x68, 0x8B, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE,
        0x42, 0x60, 0x82};
    static const unsigned char rgba_png[] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
        0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00,
        0x0D, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9C, 0x63, 0xE0, 0x12, 0x91, 0x6B,
        0x00, 0x00, 0x01, 0x25, 0x00, 0xBD, 0xEE, 0x46, 0x39, 0x1E, 0x00, 0x00,
        0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82};
    static const unsigned char dynamic_png[] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x08,
        0x08, 0x02, 0x00, 0x00, 0x00, 0x4B, 0x6D, 0x29, 0xDC, 0x00, 0x00, 0x00,
        0x1E, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9C, 0x4D, 0xCD, 0xD1, 0x11, 0x80,
        0x30, 0x08, 0x03, 0xD0, 0xA4, 0x3A, 0x8E, 0xEB, 0x84, 0x79, 0x3A, 0x4F,
        0x06, 0xEA, 0x3A, 0x28, 0x56, 0x7B, 0xFD, 0xE1, 0x1E, 0x70, 0x04, 0x6E,
        0x5C, 0x0C, 0x2A, 0x00, 0x00, 0x00, 0x1E, 0x49, 0x44, 0x41, 0x54, 0x00,
        0x90, 0x65, 0x38, 0x9D, 0xBB, 0xA9, 0xA2, 0x14, 0x64, 0x55, 0x2D, 0xB7,
        0xEA, 0x18, 0x7C, 0x06, 0x73, 0xF3, 0xFB, 0xB0, 0xCD, 0xD1, 0xD5, 0x2F,
        0x8D, 0xA1, 0xDE, 0x97, 0x4F, 0x8A, 0x8A, 0x01, 0xD0, 0x00, 0x00, 0x00,
        0x1E, 0x49, 0x44, 0x41, 0x54, 0x32, 0xEA, 0x9C, 0x15, 0x48, 0x72, 0x19,
        0x4F, 0xAA, 0x33, 0x53, 0x40, 0x6A, 0x37, 0x6D, 0x54, 0xF2, 0xF7, 0x99,
        0xCB, 0xED, 0xED, 0xE6, 0x38, 0x76, 0xDF, 0xBF, 0x57, 0x4C, 0x4E, 0x66,
        0xD8, 0x3D, 0x4A, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE,
        0x42, 0x60, 0x82};
    unsigned int decoded_width = 0, decoded_height = 0;
    decoded_rows = 0;
    assert(png_decode(png_fixture_read, (void *)rgb_png, sizeof(rgb_png), png_fixture_row, 0,
                      &decoded_width, &decoded_height) == 0);
    assert(decoded_width == 2 && decoded_height == 2 && decoded_rows == 2);
    assert(decoded_pixels[0] == 255 && decoded_pixels[1] == 0 && decoded_pixels[2] == 0);
    assert(decoded_pixels[3] == 0 && decoded_pixels[4] == 255 && decoded_pixels[5] == 0);
    assert(decoded_pixels[6] == 0 && decoded_pixels[7] == 0 && decoded_pixels[8] == 255);
    assert(decoded_pixels[9] == 255 && decoded_pixels[10] == 255 && decoded_pixels[11] == 255);
    decoded_rows = 0;
    assert(png_decode(png_fixture_read, (void *)rgba_png, sizeof(rgba_png), png_fixture_row, 0,
                      &decoded_width, &decoded_height) == 0);
    assert(decoded_width == 1 && decoded_height == 1 && decoded_rows == 1 && decoded_channels == 4);
    assert(decoded_pixels[0] == 10 && decoded_pixels[1] == 20 && decoded_pixels[2] == 30 &&
           decoded_pixels[3] == 128);
    decoded_dynamic_rows = 0;
    assert(png_decode(png_fixture_read, (void *)dynamic_png, sizeof(dynamic_png),
                      png_dynamic_row, 0, &decoded_width, &decoded_height) == 0);
    assert(decoded_width == 8 && decoded_height == 8 && decoded_dynamic_rows == 8);
    assert(png_decode(png_fixture_read, (void *)rgb_png, sizeof(rgb_png) - 1, png_fixture_row, 0,
                      0, 0) == -1);
    unsigned char corrupt_png[sizeof(rgb_png)];
    for (unsigned int i = 0; i < sizeof(rgb_png); i++) corrupt_png[i] = rgb_png[i];
    corrupt_png[50] ^= 0x01;
    assert(png_decode(png_fixture_read, corrupt_png, sizeof(corrupt_png), png_fixture_row, 0, 0,
                      0) == -1);

    printf("All host unit tests passed!\n");
    return 0;
}
