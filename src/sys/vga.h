#ifndef VGA_H
#define VGA_H

#define VGA_WIDTH  320
#define VGA_HEIGHT 200

void vga_enter_mode13h(void);
void vga_exit_to_text(void);
void vga_clear(unsigned char color);
void vga_put_pixel(int x, int y, unsigned char color);
void vga_fill_rect(int x, int y, int w, int h, unsigned char color);

#endif
