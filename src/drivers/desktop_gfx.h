#ifndef DESKTOP_GFX_H
#define DESKTOP_GFX_H

#define DESKTOP_GFX_WIDTH 320u
#define DESKTOP_GFX_HEIGHT 200u

void desktop_gfx_init(void);
void desktop_gfx_present(void);
void desktop_gfx_fill_rect(int x, int y, int width, int height, unsigned char color);
void desktop_gfx_xor_pixel(int x, int y, unsigned char color);
void desktop_gfx_set_palette_entry(unsigned char index, unsigned char red, unsigned char green,
                                   unsigned char blue);
void desktop_gfx_draw_string(int x, int y, const char *text, unsigned char color);
void desktop_gfx_blit_rgb(const unsigned char *pixels, unsigned int width, unsigned int height);

#endif
