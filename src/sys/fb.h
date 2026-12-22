#ifndef FB_H
#define FB_H

typedef struct {
    unsigned long long addr;
    unsigned int pitch;
    unsigned int width;
    unsigned int height;
    unsigned char bpp;
    unsigned char type;
    unsigned char red_pos;
    unsigned char red_size;
    unsigned char green_pos;
    unsigned char green_size;
    unsigned char blue_pos;
    unsigned char blue_size;
} FramebufferInfo;

void fb_init(const FramebufferInfo *info);
int fb_is_active(void);
void fb_get_info(unsigned int *width, unsigned int *height, unsigned char *bpp);
void fb_map_pages(unsigned int *page_directory);
void fb_clear(unsigned char attr);
void fb_put_cell(int x, int y, char c, unsigned char attr);
void fb_scroll(void);
void fb_update_cursor(int x, int y);
void fb_gfx_clear(unsigned char color);
void fb_gfx_fill_rect(int x, int y, int width, int height,
                      unsigned char color);
void fb_gfx_xor_rect(int x, int y, int width, int height,
                     unsigned char color);
void fb_gfx_set_palette_entry(unsigned char index, unsigned char red,
                              unsigned char green, unsigned char blue);
void fb_gfx_draw_string(int x, int y, const char *text, unsigned char color);
unsigned char fb_font_row(unsigned char character, unsigned char row);

#endif
