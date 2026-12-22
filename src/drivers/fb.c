#include <drivers/fb.h>
#include <mm/memory.h>

#define FB_COLS 80
#define FB_ROWS 25
#define FB_MAX_PHYS 0x100000000ULL
#define FB_MAX_BYTES (16u * 1024u * 1024u)

typedef struct {
    unsigned char ch;
    unsigned char attr;
} FbCell;

static int fb_active;
static unsigned char *fb_base;
static unsigned int fb_phys_start;
static unsigned int fb_byte_size;
static unsigned int fb_pitch;
static unsigned int fb_width;
static unsigned int fb_height;
static unsigned char fb_bpp;
static unsigned char fb_bytes_pp;
static unsigned char fb_red_pos;
static unsigned char fb_green_pos;
static unsigned char fb_blue_pos;
static unsigned char fb_red_size;
static unsigned char fb_green_size;
static unsigned char fb_blue_size;

static unsigned int fb_scale;
static unsigned int fb_origin_x;
static unsigned int fb_origin_y;
static int fb_cursor_x = -1;
static int fb_cursor_y = -1;
static FbCell fb_cells[FB_ROWS][FB_COLS];

/* Standard 16-color VGA palette (0xRRGGBB) */
static unsigned int vga_palette[16] = {
    0x000000u, /* 0: black */
    0x0000AAu, /* 1: blue */
    0x00AA00u, /* 2: green */
    0x00AAAAu, /* 3: cyan */
    0xAA0000u, /* 4: red */
    0xAA00AAu, /* 5: magenta */
    0xAA5500u, /* 6: brown */
    0xAAAAAAu, /* 7: light gray */
    0x555555u, /* 8: dark gray */
    0x5555FFu, /* 9: bright blue */
    0x55FF55u, /* 10: bright green */
    0x55FFFFu, /* 11: bright cyan */
    0xFF5555u, /* 12: bright red */
    0xFF55FFu, /* 13: bright magenta */
    0xFFFF55u, /* 14: yellow */
    0xFFFFFFu  /* 15: white */
};

/* Crisp 8x8 ASCII bitmap font (0x20..0x7E), MSB = leftmost pixel */
static const unsigned char font_8x8[95][8] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, /* 0x20 ' ' */
    {0x18, 0x3C, 0x3C, 0x18, 0x18, 0x00, 0x18, 0x00}, /* 0x21 '!' */
    {0x66, 0x66, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00}, /* 0x22 '"' */
    {0x6C, 0x6C, 0xFE, 0x6C, 0xFE, 0x6C, 0x6C, 0x00}, /* 0x23 '#' */
    {0x18, 0x3E, 0x60, 0x3C, 0x06, 0x7C, 0x18, 0x00}, /* 0x24 '$' */
    {0x00, 0xC6, 0xCC, 0x18, 0x30, 0x66, 0xC6, 0x00}, /* 0x25 '%' */
    {0x38, 0x6C, 0x38, 0x76, 0xDC, 0xCC, 0x76, 0x00}, /* 0x26 '&' */
    {0x18, 0x18, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00}, /* 0x27 ''' */
    {0x0C, 0x18, 0x30, 0x30, 0x30, 0x18, 0x0C, 0x00}, /* 0x28 '(' */
    {0x30, 0x18, 0x0C, 0x0C, 0x0C, 0x18, 0x30, 0x00}, /* 0x29 ')' */
    {0x00, 0x66, 0x3C, 0xFF, 0x3C, 0x66, 0x00, 0x00}, /* 0x2A '*' */
    {0x00, 0x18, 0x18, 0x7E, 0x18, 0x18, 0x00, 0x00}, /* 0x2B '+' */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x30}, /* 0x2C ',' */
    {0x00, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00}, /* 0x2D '-' */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00}, /* 0x2E '.' */
    {0x06, 0x0C, 0x18, 0x30, 0x60, 0xC0, 0x80, 0x00}, /* 0x2F '/' */
    {0x7C, 0xC6, 0xCE, 0xDE, 0xF6, 0xE6, 0x7C, 0x00}, /* 0x30 '0' */
    {0x18, 0x38, 0x18, 0x18, 0x18, 0x18, 0x7E, 0x00}, /* 0x31 '1' */
    {0x7C, 0xC6, 0x06, 0x1C, 0x30, 0x66, 0xFE, 0x00}, /* 0x32 '2' */
    {0x7C, 0xC6, 0x06, 0x3C, 0x06, 0xC6, 0x7C, 0x00}, /* 0x33 '3' */
    {0x0C, 0x1C, 0x3C, 0x6C, 0xFE, 0x0C, 0x1E, 0x00}, /* 0x34 '4' */
    {0xFE, 0xC0, 0xFC, 0x06, 0x06, 0xC6, 0x7C, 0x00}, /* 0x35 '5' */
    {0x38, 0x60, 0xC0, 0xFC, 0xC6, 0xC6, 0x7C, 0x00}, /* 0x36 '6' */
    {0xFE, 0xC6, 0x0C, 0x18, 0x30, 0x30, 0x30, 0x00}, /* 0x37 '7' */
    {0x7C, 0xC6, 0xC6, 0x7C, 0xC6, 0xC6, 0x7C, 0x00}, /* 0x38 '8' */
    {0x7C, 0xC6, 0xC6, 0x7E, 0x06, 0x0C, 0x78, 0x00}, /* 0x39 '9' */
    {0x00, 0x18, 0x18, 0x00, 0x00, 0x18, 0x18, 0x00}, /* 0x3A ':' */
    {0x00, 0x18, 0x18, 0x00, 0x00, 0x18, 0x18, 0x30}, /* 0x3B ';' */
    {0x0C, 0x18, 0x30, 0x60, 0x30, 0x18, 0x0C, 0x00}, /* 0x3C '<' */
    {0x00, 0x00, 0x7E, 0x00, 0x7E, 0x00, 0x00, 0x00}, /* 0x3D '=' */
    {0x60, 0x30, 0x18, 0x0C, 0x18, 0x30, 0x60, 0x00}, /* 0x3E '>' */
    {0x7C, 0xC6, 0x0C, 0x18, 0x18, 0x00, 0x18, 0x00}, /* 0x3F '?' */
    {0x7C, 0xC6, 0xDE, 0xDE, 0xDC, 0xC0, 0x7C, 0x00}, /* 0x40 '@' */
    {0x38, 0x6C, 0xC6, 0xFE, 0xC6, 0xC6, 0xC6, 0x00}, /* 0x41 'A' */
    {0xFC, 0x66, 0x66, 0x7C, 0x66, 0x66, 0xFC, 0x00}, /* 0x42 'B' */
    {0x3C, 0x66, 0xC0, 0xC0, 0xC0, 0x66, 0x3C, 0x00}, /* 0x43 'C' */
    {0xF8, 0x6C, 0x66, 0x66, 0x66, 0x6C, 0xF8, 0x00}, /* 0x44 'D' */
    {0xFE, 0x62, 0x68, 0x78, 0x68, 0x62, 0xFE, 0x00}, /* 0x45 'E' */
    {0xFE, 0x62, 0x68, 0x78, 0x68, 0x60, 0xF0, 0x00}, /* 0x46 'F' */
    {0x3C, 0x66, 0xC0, 0xC0, 0xCE, 0x66, 0x3E, 0x00}, /* 0x47 'G' */
    {0xC6, 0xC6, 0xC6, 0xFE, 0xC6, 0xC6, 0xC6, 0x00}, /* 0x48 'H' */
    {0x3C, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00}, /* 0x49 'I' */
    {0x1E, 0x0C, 0x0C, 0x0C, 0xCC, 0xCC, 0x78, 0x00}, /* 0x4A 'J' */
    {0xE6, 0x66, 0x6C, 0x78, 0x6C, 0x66, 0xE6, 0x00}, /* 0x4B 'K' */
    {0xF0, 0x60, 0x60, 0x60, 0x62, 0x66, 0xFE, 0x00}, /* 0x4C 'L' */
    {0xC6, 0xEE, 0xFE, 0xD6, 0xC6, 0xC6, 0xC6, 0x00}, /* 0x4D 'M' */
    {0xC6, 0xE6, 0xF6, 0xDE, 0xCE, 0xC6, 0xC6, 0x00}, /* 0x4E 'N' */
    {0x7C, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C, 0x00}, /* 0x4F 'O' */
    {0xFC, 0x66, 0x66, 0x7C, 0x60, 0x60, 0xF0, 0x00}, /* 0x50 'P' */
    {0x7C, 0xC6, 0xC6, 0xC6, 0xD6, 0xDE, 0x7C, 0x06}, /* 0x51 'Q' */
    {0xFC, 0x66, 0x66, 0x7C, 0x6C, 0x66, 0xE6, 0x00}, /* 0x52 'R' */
    {0x7C, 0xC6, 0x60, 0x38, 0x0C, 0xC6, 0x7C, 0x00}, /* 0x53 'S' */
    {0x7E, 0x5A, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00}, /* 0x54 'T' */
    {0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C, 0x00}, /* 0x55 'U' */
    {0xC6, 0xC6, 0xC6, 0xC6, 0x6C, 0x38, 0x10, 0x00}, /* 0x56 'V' */
    {0xC6, 0xC6, 0xC6, 0xD6, 0xFE, 0xEE, 0xC6, 0x00}, /* 0x57 'W' */
    {0xC6, 0xC6, 0x6C, 0x38, 0x6C, 0xC6, 0xC6, 0x00}, /* 0x58 'X' */
    {0x66, 0x66, 0x66, 0x3C, 0x18, 0x18, 0x3C, 0x00}, /* 0x59 'Y' */
    {0xFE, 0xC6, 0x0C, 0x18, 0x32, 0x66, 0xFE, 0x00}, /* 0x5A 'Z' */
    {0x3C, 0x30, 0x30, 0x30, 0x30, 0x30, 0x3C, 0x00}, /* 0x5B '[' */
    {0xC0, 0x60, 0x30, 0x18, 0x0C, 0x06, 0x02, 0x00}, /* 0x5C '\' */
    {0x3C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x3C, 0x00}, /* 0x5D ']' */
    {0x10, 0x38, 0x6C, 0xC6, 0x00, 0x00, 0x00, 0x00}, /* 0x5E '^' */
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF}, /* 0x5F '_' */
    {0x30, 0x18, 0x0C, 0x00, 0x00, 0x00, 0x00, 0x00}, /* 0x60 '`' */
    {0x00, 0x00, 0x78, 0x0C, 0x7C, 0xCC, 0x76, 0x00}, /* 0x61 'a' */
    {0xE0, 0x60, 0x7C, 0x66, 0x66, 0x66, 0xDC, 0x00}, /* 0x62 'b' */
    {0x00, 0x00, 0x7C, 0xC6, 0xC0, 0xC6, 0x7C, 0x00}, /* 0x63 'c' */
    {0x1C, 0x0C, 0x7C, 0xCC, 0xCC, 0xCC, 0x76, 0x00}, /* 0x64 'd' */
    {0x00, 0x00, 0x7C, 0xC6, 0xFE, 0xC0, 0x7C, 0x00}, /* 0x65 'e' */
    {0x38, 0x6C, 0x60, 0xF8, 0x60, 0x60, 0xF0, 0x00}, /* 0x66 'f' */
    {0x00, 0x00, 0x76, 0xCC, 0xCC, 0x7C, 0x0C, 0xF8}, /* 0x67 'g' */
    {0xE0, 0x60, 0x6C, 0x76, 0x66, 0x66, 0xE6, 0x00}, /* 0x68 'h' */
    {0x18, 0x00, 0x38, 0x18, 0x18, 0x18, 0x3C, 0x00}, /* 0x69 'i' */
    {0x06, 0x00, 0x0E, 0x06, 0x06, 0x66, 0x66, 0x3C}, /* 0x6A 'j' */
    {0xE0, 0x60, 0x66, 0x6C, 0x78, 0x6C, 0xE6, 0x00}, /* 0x6B 'k' */
    {0x38, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00}, /* 0x6C 'l' */
    {0x00, 0x00, 0xEC, 0xFE, 0xD6, 0xD6, 0xC6, 0x00}, /* 0x6D 'm' */
    {0x00, 0x00, 0xDC, 0x66, 0x66, 0x66, 0x66, 0x00}, /* 0x6E 'n' */
    {0x00, 0x00, 0x7C, 0xC6, 0xC6, 0xC6, 0x7C, 0x00}, /* 0x6F 'o' */
    {0x00, 0x00, 0xDC, 0x66, 0x66, 0x7C, 0x60, 0xF0}, /* 0x70 'p' */
    {0x00, 0x00, 0x76, 0xCC, 0xCC, 0x7C, 0x0C, 0x1E}, /* 0x71 'q' */
    {0x00, 0x00, 0xDC, 0x76, 0x66, 0x60, 0xF0, 0x00}, /* 0x72 'r' */
    {0x00, 0x00, 0x7E, 0xC0, 0x7C, 0x06, 0xFC, 0x00}, /* 0x73 's' */
    {0x30, 0x30, 0xFC, 0x30, 0x30, 0x36, 0x1C, 0x00}, /* 0x74 't' */
    {0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0x76, 0x00}, /* 0x75 'u' */
    {0x00, 0x00, 0xC6, 0xC6, 0xC6, 0x6C, 0x38, 0x00}, /* 0x76 'v' */
    {0x00, 0x00, 0xC6, 0xD6, 0xD6, 0xFE, 0x6C, 0x00}, /* 0x77 'w' */
    {0x00, 0x00, 0xC6, 0x6C, 0x38, 0x6C, 0xC6, 0x00}, /* 0x78 'x' */
    {0x00, 0x00, 0xC6, 0xC6, 0xC6, 0x7E, 0x06, 0xFC}, /* 0x79 'y' */
    {0x00, 0x00, 0xFE, 0x0C, 0x38, 0x60, 0xFE, 0x00}, /* 0x7A 'z' */
    {0x0E, 0x18, 0x18, 0x70, 0x18, 0x18, 0x0E, 0x00}, /* 0x7B '{' */
    {0x18, 0x18, 0x18, 0x00, 0x18, 0x18, 0x18, 0x00}, /* 0x7C '|' */
    {0x70, 0x18, 0x18, 0x0E, 0x18, 0x18, 0x70, 0x00}, /* 0x7D '}' */
    {0x76, 0xDC, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}  /* 0x7E '~' */
};

unsigned char fb_font_row(unsigned char character, unsigned char row) {
    if (row >= 8 || character < 0x20 || character > 0x7E) return 0;
    return font_8x8[character - 0x20][row];
}

static unsigned int pack_channel(unsigned int val, unsigned char size, unsigned char pos) {
    if (size == 0) return 0;
    if (size < 8) {
        val >>= (8u - size);
    } else if (size > 8) {
        val <<= (size - 8u);
    }
    unsigned int mask = (size >= 32) ? 0xFFFFFFFFu : ((1u << size) - 1u);
    return (val & mask) << pos;
}

static unsigned int vga_color_to_pixel(unsigned char idx) {
    unsigned int rgb = vga_palette[idx & 0x0Fu];
    unsigned int r = (rgb >> 16) & 0xFFu;
    unsigned int g = (rgb >> 8) & 0xFFu;
    unsigned int b = rgb & 0xFFu;
    return pack_channel(r, fb_red_size, fb_red_pos) | pack_channel(g, fb_green_size, fb_green_pos) |
           pack_channel(b, fb_blue_size, fb_blue_pos);
}

static int valid_channel_layout(unsigned int bpp, unsigned char red_pos, unsigned char red_size,
                                unsigned char green_pos, unsigned char green_size,
                                unsigned char blue_pos, unsigned char blue_size) {
    if (!red_size || red_size > 8u || !green_size || green_size > 8u || !blue_size ||
        blue_size > 8u || red_pos + red_size > bpp || green_pos + green_size > bpp ||
        blue_pos + blue_size > bpp) {
        return 0;
    }

    unsigned int red_mask = ((1u << red_size) - 1u) << red_pos;
    unsigned int green_mask = ((1u << green_size) - 1u) << green_pos;
    unsigned int blue_mask = ((1u << blue_size) - 1u) << blue_pos;
    return !(red_mask & green_mask) && !(red_mask & blue_mask) && !(green_mask & blue_mask);
}

static void write_pixel(unsigned int px, unsigned int py, unsigned int color) {
    if (px >= fb_width || py >= fb_height) return;
    volatile unsigned char *dst = fb_base + py * fb_pitch + px * fb_bytes_pp;
    if (fb_bytes_pp == 4) {
        *(volatile unsigned int *)dst = color;
    } else if (fb_bytes_pp == 3) {
        dst[0] = (unsigned char)(color & 0xFFu);
        dst[1] = (unsigned char)((color >> 8) & 0xFFu);
        dst[2] = (unsigned char)((color >> 16) & 0xFFu);
    }
}

static unsigned int read_pixel(unsigned int px, unsigned int py) {
    volatile unsigned char *src = fb_base + py * fb_pitch + px * fb_bytes_pp;
    if (fb_bytes_pp == 4) return *(volatile unsigned int *)src;
    return (unsigned int)src[0] | ((unsigned int)src[1] << 8) | ((unsigned int)src[2] << 16);
}

void fb_gfx_clear(unsigned char color) {
    fb_gfx_fill_rect(0, 0, (int)fb_width, (int)fb_height, color);
}

void fb_gfx_fill_rect(int x, int y, int width, int height, unsigned char color) {
    if (!fb_active || width <= 0 || height <= 0) return;
    int right = x + width;
    int bottom = y + height;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > (int)fb_width) right = (int)fb_width;
    if (bottom > (int)fb_height) bottom = (int)fb_height;
    if (x >= right || y >= bottom) return;

    unsigned int pixel = vga_color_to_pixel(color);
    for (int py = y; py < bottom; py++) {
        for (int px = x; px < right; px++) {
            write_pixel((unsigned int)px, (unsigned int)py, pixel);
        }
    }
}

void fb_gfx_xor_rect(int x, int y, int width, int height, unsigned char color) {
    if (!fb_active || width <= 0 || height <= 0) return;
    int right = x + width;
    int bottom = y + height;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > (int)fb_width) right = (int)fb_width;
    if (bottom > (int)fb_height) bottom = (int)fb_height;
    if (x >= right || y >= bottom) return;

    unsigned int mask = vga_color_to_pixel(color);
    for (int py = y; py < bottom; py++) {
        for (int px = x; px < right; px++) {
            unsigned int old = read_pixel((unsigned int)px, (unsigned int)py);
            write_pixel((unsigned int)px, (unsigned int)py, old ^ mask);
        }
    }
}

void fb_gfx_set_palette_entry(unsigned char index, unsigned char red, unsigned char green,
                              unsigned char blue) {
    if (index >= 16) return;
    vga_palette[index] = ((unsigned int)red << 16) | ((unsigned int)green << 8) | blue;
}

void fb_gfx_draw_string(int x, int y, const char *text, unsigned char color) {
    if (!fb_active || !text) return;
    int origin_x = x;
    unsigned int pixel = vga_color_to_pixel(color);
    while (*text) {
        unsigned char character = (unsigned char)*text++;
        if (character == '\n') {
            x = origin_x;
            y += 16;
            continue;
        }
        if (character < 0x20 || character > 0x7E) character = ' ';
        const unsigned char *glyph = font_8x8[character - 0x20];
        for (int row = 0; row < 8; row++) {
            for (int col = 0; col < 8; col++) {
                if (glyph[row] & (0x80u >> col)) {
                    int px = x + col;
                    int py = y + row * 2;
                    if (px >= 0 && px < (int)fb_width && py >= 0 && py + 1 < (int)fb_height) {
                        write_pixel((unsigned int)px, (unsigned int)py, pixel);
                        write_pixel((unsigned int)px, (unsigned int)(py + 1), pixel);
                    }
                }
            }
        }
        x += 8;
    }
}

static void draw_glyph(int cell_x, int cell_y, unsigned char ch, unsigned char attr) {
    if (cell_x < 0 || cell_x >= FB_COLS || cell_y < 0 || cell_y >= FB_ROWS) return;

    unsigned int fg = vga_color_to_pixel(attr & 0x0Fu);
    unsigned int bg = vga_color_to_pixel((attr >> 4) & 0x0Fu);
    unsigned int scale_x = fb_scale;
    unsigned int scale_y = fb_scale * 2u;
    unsigned int base_x = fb_origin_x + (unsigned int)cell_x * 8u * scale_x;
    unsigned int base_y = fb_origin_y + (unsigned int)cell_y * 8u * scale_y;

    const unsigned char *glyph;
    if (ch >= 0x20 && ch <= 0x7E) {
        glyph = font_8x8[ch - 0x20];
    } else {
        glyph = font_8x8[0];
    }

    for (unsigned int row = 0; row < 8u; row++) {
        unsigned char bits = glyph[row];
        for (unsigned int sy = 0; sy < scale_y; sy++) {
            unsigned int py = base_y + row * scale_y + sy;
            if (py >= fb_height) continue;
            volatile unsigned char *line = fb_base + py * fb_pitch + base_x * fb_bytes_pp;
            for (unsigned int col = 0; col < 8u; col++) {
                unsigned int color = (bits & (0x80u >> col)) ? fg : bg;
                for (unsigned int sx = 0; sx < scale_x; sx++) {
                    if (fb_bytes_pp == 4) {
                        *(volatile unsigned int *)line = color;
                    } else {
                        line[0] = (unsigned char)(color & 0xFFu);
                        line[1] = (unsigned char)((color >> 8) & 0xFFu);
                        line[2] = (unsigned char)((color >> 16) & 0xFFu);
                    }
                    line += fb_bytes_pp;
                }
            }
        }
    }
}

static void draw_cursor_bar(int cell_x, int cell_y) {
    if (cell_x < 0 || cell_x >= FB_COLS || cell_y < 0 || cell_y >= FB_ROWS) return;
    unsigned char attr = fb_cells[cell_y][cell_x].attr;
    unsigned int fg = vga_color_to_pixel(attr & 0x0Fu);
    unsigned int scale_x = fb_scale;
    unsigned int scale_y = fb_scale * 2u;
    unsigned int base_x = fb_origin_x + (unsigned int)cell_x * 8u * scale_x;
    unsigned int base_y = fb_origin_y + (unsigned int)cell_y * 8u * scale_y;
    unsigned int bar_h = fb_scale * 2u;
    unsigned int bar_y = base_y + 8u * scale_y - bar_h;

    for (unsigned int dy = 0; dy < bar_h; dy++) {
        for (unsigned int dx = 0; dx < 8u * scale_x; dx++) {
            write_pixel(base_x + dx, bar_y + dy, fg);
        }
    }
}

void fb_init(const FramebufferInfo *info) {
    fb_active = 0;
    fb_base = 0;
    fb_phys_start = 0;
    fb_byte_size = 0;
    fb_cursor_x = -1;
    fb_cursor_y = -1;

    if (!info || info->type != 1 || info->addr == 0) return;
    if (info->bpp != 32 && info->bpp != 24) return;
    if (info->width > 1920u || info->height > 1080u) return;
    if (info->width < FB_COLS * 8u || info->height < FB_ROWS * 16u) return;
    unsigned int bytes_pp = (unsigned int)(info->bpp / 8u);
    if (info->width > 0xFFFFFFFFu / bytes_pp ||
        info->pitch < info->width * bytes_pp) return;
    if (info->pitch - info->width * bytes_pp > 4096u) return;
    unsigned char red_size = info->red_size ? info->red_size : 8u;
    unsigned char green_size = info->green_size ? info->green_size : 8u;
    unsigned char blue_size = info->blue_size ? info->blue_size : 8u;
    if (!valid_channel_layout(info->bpp, info->red_pos, red_size, info->green_pos, green_size,
                              info->blue_pos, blue_size)) return;

    unsigned long long size = (unsigned long long)info->pitch * (unsigned long long)info->height;
    if (info->addr >= FB_MAX_PHYS || size == 0 || size > FB_MAX_BYTES ||
        size > FB_MAX_PHYS - info->addr) return;

    fb_phys_start = (unsigned int)info->addr;
    fb_base = (unsigned char *)(unsigned long)fb_phys_start;
    fb_byte_size = (unsigned int)size;
    fb_pitch = info->pitch;
    fb_width = info->width;
    fb_height = info->height;
    fb_bpp = info->bpp;
    fb_bytes_pp = (unsigned char)(info->bpp / 8u);

    fb_red_pos = info->red_pos;
    fb_red_size = info->red_size ? info->red_size : 8u;
    fb_green_pos = info->green_pos;
    fb_green_size = info->green_size ? info->green_size : 8u;
    fb_blue_pos = info->blue_pos;
    fb_blue_size = info->blue_size ? info->blue_size : 8u;

    fb_scale = 1u;
    if (fb_width >= FB_COLS * 16u && fb_height >= FB_ROWS * 32u) {
        fb_scale = 2u;
    }

    unsigned int console_w = FB_COLS * 8u * fb_scale;
    unsigned int console_h = FB_ROWS * 16u * fb_scale;
    fb_origin_x = (fb_width - console_w) / 2u;
    fb_origin_y = (fb_height - console_h) / 2u;

    for (int y = 0; y < FB_ROWS; y++) {
        for (int x = 0; x < FB_COLS; x++) {
            fb_cells[y][x].ch = ' ';
            fb_cells[y][x].attr = 0x07;
        }
    }

    fb_active = 1;
}

int fb_is_active(void) {
    return fb_active;
}

void fb_get_info(unsigned int *width, unsigned int *height, unsigned char *bpp) {
    if (width) *width = fb_width;
    if (height) *height = fb_height;
    if (bpp) *bpp = fb_bpp;
}

int fb_get_config(FramebufferInfo *info) {
    if (!fb_active || !info) return 0;
    info->addr = fb_phys_start;
    info->pitch = fb_pitch;
    info->width = fb_width;
    info->height = fb_height;
    info->bpp = fb_bpp;
    info->type = 1;
    info->red_pos = fb_red_pos;
    info->red_size = fb_red_size;
    info->green_pos = fb_green_pos;
    info->green_size = fb_green_size;
    info->blue_pos = fb_blue_pos;
    info->blue_size = fb_blue_size;
    return 1;
}

void fb_map_pages(unsigned int *page_directory) {
    if (!fb_active || !page_directory || !fb_byte_size) return;

    unsigned int start = fb_phys_start & ~(PAGE_SIZE - 1u);
    unsigned long long end_raw = (unsigned long long)fb_phys_start + fb_byte_size;
    unsigned long long end =
        (end_raw + PAGE_SIZE - 1u) & ~((unsigned long long)PAGE_SIZE - 1u);

    for (unsigned long long mapped_addr = start; mapped_addr < end; mapped_addr += PAGE_SIZE) {
        unsigned int addr = (unsigned int)mapped_addr;
        unsigned int pd_idx = addr >> 22;
        unsigned int pt_idx = (addr >> 12) & 0x3FFu;

        unsigned int *pt;
        if (!(page_directory[pd_idx] & 0x01u)) {
            unsigned int pt_phys = allocate_physical_frame();
            if (!pt_phys) return;
            page_directory[pd_idx] = pt_phys | 0x03u; /* present + read/write, supervisor */
            pt = (unsigned int *)pt_phys;
        } else {
            pt = (unsigned int *)(page_directory[pd_idx] & ~0xFFFu);
        }

        pt[pt_idx] = addr | 0x03u;
    }
}

void fb_clear(unsigned char attr) {
    if (!fb_active) return;

    unsigned int bg = vga_color_to_pixel((attr >> 4) & 0x0Fu);
    for (unsigned int y = 0; y < fb_height; y++) {
        volatile unsigned char *line = fb_base + y * fb_pitch;
        for (unsigned int x = 0; x < fb_width; x++) {
            if (fb_bytes_pp == 4) {
                *(volatile unsigned int *)line = bg;
            } else {
                line[0] = (unsigned char)(bg & 0xFFu);
                line[1] = (unsigned char)((bg >> 8) & 0xFFu);
                line[2] = (unsigned char)((bg >> 16) & 0xFFu);
            }
            line += fb_bytes_pp;
        }
    }

    for (int y = 0; y < FB_ROWS; y++) {
        for (int x = 0; x < FB_COLS; x++) {
            fb_cells[y][x].ch = ' ';
            fb_cells[y][x].attr = attr;
        }
    }
    fb_cursor_x = -1;
    fb_cursor_y = -1;
}

void fb_put_cell(int x, int y, char c, unsigned char attr) {
    if (!fb_active || x < 0 || x >= FB_COLS || y < 0 || y >= FB_ROWS) return;

    unsigned char uc = (unsigned char)c;
    fb_cells[y][x].ch = uc;
    fb_cells[y][x].attr = attr;
    draw_glyph(x, y, uc, attr);
    if (fb_cursor_x == x && fb_cursor_y == y) {
        draw_cursor_bar(x, y);
    }
}

void fb_scroll(void) {
    if (!fb_active) return;

    if (fb_cursor_x >= 0 && fb_cursor_y >= 0) {
        draw_glyph(fb_cursor_x, fb_cursor_y, fb_cells[fb_cursor_y][fb_cursor_x].ch,
                   fb_cells[fb_cursor_y][fb_cursor_x].attr);
        fb_cursor_x = -1;
        fb_cursor_y = -1;
    }

    for (int y = 0; y < FB_ROWS - 1; y++) {
        for (int x = 0; x < FB_COLS; x++) {
            FbCell next = fb_cells[y + 1][x];
            if (fb_cells[y][x].ch != next.ch || fb_cells[y][x].attr != next.attr) {
                fb_cells[y][x] = next;
                draw_glyph(x, y, next.ch, next.attr);
            }
        }
    }

    for (int x = 0; x < FB_COLS; x++) {
        if (fb_cells[FB_ROWS - 1][x].ch != ' ' || fb_cells[FB_ROWS - 1][x].attr != 0x07) {
            fb_cells[FB_ROWS - 1][x].ch = ' ';
            fb_cells[FB_ROWS - 1][x].attr = 0x07;
            draw_glyph(x, FB_ROWS - 1, ' ', 0x07);
        }
    }
}

void fb_update_cursor(int x, int y) {
    if (!fb_active) return;
    if (fb_cursor_x == x && fb_cursor_y == y) return;

    if (fb_cursor_x >= 0 && fb_cursor_x < FB_COLS && fb_cursor_y >= 0 && fb_cursor_y < FB_ROWS) {
        FbCell prev = fb_cells[fb_cursor_y][fb_cursor_x];
        draw_glyph(fb_cursor_x, fb_cursor_y, prev.ch, prev.attr);
    }

    fb_cursor_x = x;
    fb_cursor_y = y;
    if (x >= 0 && x < FB_COLS && y >= 0 && y < FB_ROWS) {
        draw_cursor_bar(x, y);
    }
}
