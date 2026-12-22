#include <arch/cpu.h>
#include <drivers/fb.h>
#include <drivers/vga.h>
#include <lib/functions.h>

static unsigned char *const vga_fb = (unsigned char *)0xA0000;
static unsigned char saved_font[8192];
static int font_saved = 0;

static void vga_save_font(void) {
    if (font_saved) return;
    /* Read Plane 2 (font) at 0xA0000 */
    outb(0x3C4, 0x04);
    outb(0x3C5, 0x06); /* disable odd/even */
    outb(0x3CE, 0x04);
    outb(0x3CF, 0x02); /* read map select = plane 2 */
    outb(0x3CE, 0x05);
    outb(0x3CF, 0x00); /* read mode 0 */
    outb(0x3CE, 0x06);
    outb(0x3CF, 0x00); /* map at 0xA0000 */
    for (unsigned int i = 0; i < sizeof(saved_font); i++) {
        saved_font[i] = vga_fb[i];
    }
    font_saved = 1;
}

static void vga_restore_font(void) {
    if (!font_saved) return;
    /* Write Plane 2 (font) at 0xA0000 */
    outb(0x3C4, 0x02);
    outb(0x3C5, 0x04); /* write to plane 2 */
    outb(0x3C4, 0x04);
    outb(0x3C5, 0x06); /* sequential */
    outb(0x3CE, 0x05);
    outb(0x3CF, 0x00); /* write mode 0 */
    outb(0x3CE, 0x06);
    outb(0x3CF, 0x00); /* map at 0xA0000 */
    for (unsigned int i = 0; i < sizeof(saved_font); i++) {
        vga_fb[i] = saved_font[i];
    }
}

static const unsigned char mode13h_regs[] = {/* MISC */ 0x63,
                                             /* SEQ */ 0x03,
                                             0x01,
                                             0x0F,
                                             0x00,
                                             0x0E,
                                             /* CRTC */ 0x5F,
                                             0x4F,
                                             0x50,
                                             0x82,
                                             0x54,
                                             0x80,
                                             0xBF,
                                             0x1F,
                                             0x00,
                                             0x41,
                                             0x00,
                                             0x00,
                                             0x00,
                                             0x00,
                                             0x00,
                                             0x00,
                                             0x9C,
                                             0x0E,
                                             0x8F,
                                             0x28,
                                             0x40,
                                             0x96,
                                             0xB9,
                                             0xA3,
                                             0xFF,
                                             /* GC */ 0x00,
                                             0x00,
                                             0x00,
                                             0x00,
                                             0x00,
                                             0x40,
                                             0x05,
                                             0x0F,
                                             0xFF,
                                             /* AC */ 0x00,
                                             0x01,
                                             0x02,
                                             0x03,
                                             0x04,
                                             0x05,
                                             0x06,
                                             0x07,
                                             0x08,
                                             0x09,
                                             0x0A,
                                             0x0B,
                                             0x0C,
                                             0x0D,
                                             0x0E,
                                             0x0F,
                                             0x41,
                                             0x00,
                                             0x0F,
                                             0x00,
                                             0x00};

static const unsigned char mode03h_regs[] = {/* MISC */ 0x67,
                                             /* SEQ */ 0x03,
                                             0x00,
                                             0x03,
                                             0x00,
                                             0x02,
                                             /* CRTC */ 0x5F,
                                             0x4F,
                                             0x50,
                                             0x82,
                                             0x55,
                                             0x81,
                                             0xBF,
                                             0x1F,
                                             0x00,
                                             0x4F,
                                             0x0D,
                                             0x0E,
                                             0x00,
                                             0x00,
                                             0x00,
                                             0x50,
                                             0x9C,
                                             0x0E,
                                             0x8F,
                                             0x28,
                                             0x1F,
                                             0x96,
                                             0xB9,
                                             0xA3,
                                             0xFF,
                                             /* GC */ 0x00,
                                             0x00,
                                             0x00,
                                             0x00,
                                             0x00,
                                             0x10,
                                             0x0E,
                                             0x00,
                                             0xFF,
                                             /* AC */ 0x00,
                                             0x01,
                                             0x02,
                                             0x03,
                                             0x04,
                                             0x05,
                                             0x14,
                                             0x07,
                                             0x38,
                                             0x39,
                                             0x3A,
                                             0x3B,
                                             0x3C,
                                             0x3D,
                                             0x3E,
                                             0x3F,
                                             0x0C,
                                             0x00,
                                             0x0F,
                                             0x08,
                                             0x00};

static void vga_write_regs(const unsigned char *regs) {
    outb(0x3C2, *regs++);
    for (unsigned char i = 0; i < 5; i++) {
        outb(0x3C4, i);
        outb(0x3C5, *regs++);
    }
    outb(0x3D4, 0x03);
    outb(0x3D5, inb(0x3D5) | 0x80);
    outb(0x3D4, 0x11);
    outb(0x3D5, inb(0x3D5) & ~0x80);
    for (unsigned char i = 0; i < 25; i++) {
        outb(0x3D4, i);
        outb(0x3D5, *regs++);
    }
    for (unsigned char i = 0; i < 9; i++) {
        outb(0x3CE, i);
        outb(0x3CF, *regs++);
    }
    for (unsigned char i = 0; i < 21; i++) {
        (void)inb(0x3DA);
        outb(0x3C0, i);
        outb(0x3C0, *regs++);
    }
    (void)inb(0x3DA);
    outb(0x3C0, 0x20);
}

void vga_enter_mode13h(void) {
    if (fb_is_active()) {
        fb_gfx_clear(0);
        return;
    }
    vga_save_font();
    vga_write_regs(mode13h_regs);
    vga_clear(0);
}

void vga_exit_to_text(void) {
    if (fb_is_active()) {
        clear_screen();
        return;
    }
    vga_write_regs(mode03h_regs);
    vga_restore_font();
    vga_write_regs(mode03h_regs);
    clear_screen();
}

void vga_clear(unsigned char color) {
    if (fb_is_active()) {
        fb_gfx_clear(color);
        return;
    }
    for (unsigned int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
        vga_fb[i] = color;
    }
}

void vga_put_pixel(int x, int y, unsigned char color) {
    if (x < 0 || x >= VGA_WIDTH || y < 0 || y >= VGA_HEIGHT) return;
    if (fb_is_active()) {
        fb_gfx_fill_rect(x, y, 1, 1, color);
        return;
    }
    vga_fb[y * VGA_WIDTH + x] = color;
}

void vga_xor_pixel(int x, int y, unsigned char mask) {
    if (x < 0 || x >= VGA_WIDTH || y < 0 || y >= VGA_HEIGHT) return;
    if (fb_is_active()) {
        fb_gfx_xor_rect(x, y, 1, 1, mask);
        return;
    }
    vga_fb[y * VGA_WIDTH + x] ^= mask;
}

void vga_set_palette_entry(unsigned char index, unsigned char red, unsigned char green,
                           unsigned char blue) {
    if (fb_is_active()) {
        fb_gfx_set_palette_entry(index, red, green, blue);
        return;
    }
    outb(0x3C8, index);
    outb(0x3C9, red >> 2);
    outb(0x3C9, green >> 2);
    outb(0x3C9, blue >> 2);
}

void vga_fill_rect(int x, int y, int w, int h, unsigned char color) {
    if (fb_is_active()) {
        fb_gfx_fill_rect(x, y, w, h, color);
        return;
    }
    for (int dy = 0; dy < h; dy++) {
        for (int dx = 0; dx < w; dx++) {
            vga_put_pixel(x + dx, y + dy, color);
        }
    }
}

void vga_draw_char(int x, int y, char c, unsigned char fg) {
    if (fb_is_active()) {
        unsigned char character = (unsigned char)c;
        for (int row = 0; row < 8; row++) {
            unsigned char bits = fb_font_row(character, (unsigned char)row);
            for (int col = 0; col < 8; col++) {
                if (bits & (0x80 >> col)) {
                    vga_put_pixel(x + col, y + row * 2, fg);
                    vga_put_pixel(x + col, y + row * 2 + 1, fg);
                }
            }
        }
        return;
    }
    if (!font_saved) return;
    const unsigned char *glyph = &saved_font[(unsigned char)c * 32];
    for (int row = 0; row < 16; row++) {
        unsigned char bits = glyph[row];
        for (int col = 0; col < 8; col++) {
            if (bits & (0x80 >> col)) {
                vga_put_pixel(x + col, y + row, fg);
            }
        }
    }
}

void vga_draw_string(int x, int y, const char *str, unsigned char fg) {
    int cx = x;
    while (*str) {
        if (*str == '\n') {
            cx = x;
            y += 16;
        } else {
            vga_draw_char(cx, y, *str, fg);
            cx += 8;
        }
        str++;
    }
}

void vga_draw_char_small(int x, int y, char c, unsigned char fg) {
    unsigned char character = (unsigned char)c;
    for (int row = 0; row < 8; row++) {
        unsigned char bits = fb_font_row(character, (unsigned char)row);
        for (int col = 0; col < 8; col++) {
            if (bits & (0x80 >> col)) {
                vga_put_pixel(x + col, y + row, fg);
            }
        }
    }
}

void vga_draw_string_small(int x, int y, const char *str, unsigned char fg) {
    int cx = x;
    while (*str) {
        if (*str == '\n') {
            cx = x;
            y += 9;
        } else {
            vga_draw_char_small(cx, y, *str, fg);
            cx += 8;
        }
        str++;
    }
}
