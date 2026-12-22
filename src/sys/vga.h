#ifndef VGA_H
#define VGA_H

#define VGA_WIDTH  320
#define VGA_HEIGHT 200

void vga_enter_mode13h(void);
void vga_exit_to_text(void);
void vga_clear(unsigned char color);
void vga_put_pixel(int x, int y, unsigned char color);
void vga_xor_pixel(int x, int y, unsigned char mask);
void vga_set_palette_entry(unsigned char index, unsigned char red,
                           unsigned char green, unsigned char blue);
void vga_fill_rect(int x, int y, int w, int h, unsigned char color);
void vga_draw_char(int x, int y, char c, unsigned char fg);
void vga_draw_string(int x, int y, const char *str, unsigned char fg);
void vga_draw_char_small(int x, int y, char c, unsigned char fg);
void vga_draw_string_small(int x, int y, const char *str, unsigned char fg);

#endif
