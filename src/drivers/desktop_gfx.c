#include <drivers/desktop_gfx.h>
#include <drivers/fb.h>
#include <drivers/vga.h>

static FramebufferInfo gfx_fb;
static unsigned int gfx_palette[256];
static int gfx_framebuffer;

static unsigned int pack_channel(unsigned int value, unsigned char size, unsigned char pos) {
    if (!size) return 0;
    if (size < 8) value >>= 8u - size;
    else if (size > 8) value <<= size - 8u;
    unsigned int mask = size >= 32 ? 0xFFFFFFFFu : ((1u << size) - 1u);
    return (value & mask) << pos;
}

static unsigned int pack_rgb(unsigned char red, unsigned char green, unsigned char blue) {
    return pack_channel(red, gfx_fb.red_size, gfx_fb.red_pos) |
           pack_channel(green, gfx_fb.green_size, gfx_fb.green_pos) |
           pack_channel(blue, gfx_fb.blue_size, gfx_fb.blue_pos);
}

static unsigned int map_x(unsigned int x) {
    return gfx_framebuffer ? x * gfx_fb.width / DESKTOP_GFX_WIDTH : x;
}

static unsigned int map_y(unsigned int y) {
    return gfx_framebuffer ? y * gfx_fb.height / DESKTOP_GFX_HEIGHT : y;
}

static void put_physical_pixel(unsigned int x, unsigned int y, unsigned int color) {
    unsigned char *pixel = (unsigned char *)(unsigned long)gfx_fb.addr + y * gfx_fb.pitch +
                           x * (gfx_fb.bpp / 8u);
    if (gfx_fb.bpp == 32) {
        *(volatile unsigned int *)pixel = color;
    } else {
        pixel[0] = (unsigned char)color;
        pixel[1] = (unsigned char)(color >> 8);
        pixel[2] = (unsigned char)(color >> 16);
    }
}

void desktop_gfx_init(void) {
    gfx_framebuffer = fb_get_config(&gfx_fb);
    static const unsigned char vga_rgb[16][3] = {
        {0, 0, 0},      {0, 0, 170},     {0, 170, 0},     {0, 170, 170},
        {170, 0, 0},    {170, 0, 170},   {170, 85, 0},    {170, 170, 170},
        {85, 85, 85},   {85, 85, 255},  {85, 255, 85},   {85, 255, 255},
        {255, 85, 85},  {255, 85, 255}, {255, 255, 85},  {255, 255, 255}};
    for (unsigned int i = 0; i < 16; i++) {
        gfx_palette[i] = ((unsigned int)vga_rgb[i][0] << 16) |
                         ((unsigned int)vga_rgb[i][1] << 8) | vga_rgb[i][2];
    }
    if (gfx_framebuffer) return;

    for (unsigned int i = 0; i < 256; i++) {
        unsigned char red = (unsigned char)(((i >> 5) & 7u) * 255u / 7u);
        unsigned char green = (unsigned char)(((i >> 2) & 7u) * 255u / 7u);
        unsigned char blue = (unsigned char)((i & 3u) * 255u / 3u);
        gfx_palette[i] = ((unsigned int)red << 16) | ((unsigned int)green << 8) | blue;
        vga_set_palette_entry((unsigned char)i, red, green, blue);
    }
    for (unsigned int i = 0; i < 16; i++) {
        gfx_palette[i] = ((unsigned int)vga_rgb[i][0] << 16) |
                         ((unsigned int)vga_rgb[i][1] << 8) | vga_rgb[i][2];
        vga_set_palette_entry((unsigned char)i, vga_rgb[i][0], vga_rgb[i][1], vga_rgb[i][2]);
    }
}

void desktop_gfx_fill_rect(int x, int y, int width, int height, unsigned char color) {
    if (width <= 0 || height <= 0) return;
    int right = x + width;
    int bottom = y + height;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > (int)DESKTOP_GFX_WIDTH) right = DESKTOP_GFX_WIDTH;
    if (bottom > (int)DESKTOP_GFX_HEIGHT) bottom = DESKTOP_GFX_HEIGHT;
    if (x >= right || y >= bottom) return;

    if (!gfx_framebuffer) {
        vga_fill_rect(x, y, right - x, bottom - y, color);
        return;
    }
    unsigned int pixel = pack_rgb((unsigned char)(gfx_palette[color] >> 16),
                                  (unsigned char)(gfx_palette[color] >> 8),
                                  (unsigned char)gfx_palette[color]);
    for (unsigned int py = map_y((unsigned int)y); py < map_y((unsigned int)bottom); py++) {
        for (unsigned int px = map_x((unsigned int)x); px < map_x((unsigned int)right); px++) {
            put_physical_pixel(px, py, pixel);
        }
    }
}

void desktop_gfx_xor_pixel(int x, int y, unsigned char color) {
    if (x < 0 || y < 0 || x >= (int)DESKTOP_GFX_WIDTH || y >= (int)DESKTOP_GFX_HEIGHT) return;
    if (!gfx_framebuffer) {
        vga_xor_pixel(x, y, color);
        return;
    }
    unsigned int mask = pack_rgb((unsigned char)(gfx_palette[color] >> 16),
                                 (unsigned char)(gfx_palette[color] >> 8),
                                 (unsigned char)gfx_palette[color]);
    for (unsigned int py = map_y((unsigned int)y); py < map_y((unsigned int)y + 1u); py++) {
        for (unsigned int px = map_x((unsigned int)x); px < map_x((unsigned int)x + 1u); px++) {
            unsigned char *dst = (unsigned char *)(unsigned long)gfx_fb.addr + py * gfx_fb.pitch +
                                 px * (gfx_fb.bpp / 8u);
            unsigned int old = gfx_fb.bpp == 32
                                   ? *(volatile unsigned int *)dst
                                   : (unsigned int)dst[0] | ((unsigned int)dst[1] << 8) |
                                         ((unsigned int)dst[2] << 16);
            put_physical_pixel(px, py, old ^ mask);
        }
    }
}

void desktop_gfx_set_palette_entry(unsigned char index, unsigned char red, unsigned char green,
                                   unsigned char blue) {
    gfx_palette[index] = ((unsigned int)red << 16) | ((unsigned int)green << 8) | blue;
    if (!gfx_framebuffer) vga_set_palette_entry(index, red, green, blue);
}

void desktop_gfx_draw_string(int x, int y, const char *text, unsigned char color) {
    if (!text) return;
    if (!gfx_framebuffer) {
        vga_draw_string_small(x, y, text, color);
        return;
    }
    unsigned int pixel = pack_rgb((unsigned char)(gfx_palette[color] >> 16),
                                  (unsigned char)(gfx_palette[color] >> 8),
                                  (unsigned char)gfx_palette[color]);
    for (; *text; text++, x += 8) {
        for (unsigned int row = 0; row < 8; row++) {
            unsigned char bits = fb_font_row((unsigned char)*text, (unsigned char)row);
            int logical_y = y + (int)row;
            if (logical_y < 0 || logical_y >= (int)DESKTOP_GFX_HEIGHT) continue;
            unsigned int top = map_y((unsigned int)logical_y);
            unsigned int bottom = map_y((unsigned int)logical_y + 1u);
            for (unsigned int col = 0; col < 8; col++) {
                if (!(bits & (0x80u >> col))) continue;
                int logical_x = x + (int)col;
                if (logical_x < 0 || logical_x >= (int)DESKTOP_GFX_WIDTH) continue;
                unsigned int left = map_x((unsigned int)logical_x);
                unsigned int right = map_x((unsigned int)logical_x + 1u);
                for (unsigned int py = top; py < bottom; py++) {
                    for (unsigned int px = left; px < right; px++) {
                        put_physical_pixel(px, py, pixel);
                    }
                }
            }
        }
    }
}

void desktop_gfx_blit_rgb(const unsigned char *pixels, unsigned int width, unsigned int height) {
    if (!pixels || !width || !height) return;
    if (!gfx_framebuffer) {
        for (unsigned int y = 0; y < DESKTOP_GFX_HEIGHT; y++) {
            unsigned int source_y = y * height / DESKTOP_GFX_HEIGHT;
            for (unsigned int x = 0; x < DESKTOP_GFX_WIDTH; x++) {
                unsigned int source_x = x * width / DESKTOP_GFX_WIDTH;
                const unsigned char *src = pixels + (source_y * width + source_x) * 3u;
                unsigned char index = (unsigned char)((src[0] & 0xE0u) |
                                                       ((src[1] >> 3) & 0x1Cu) |
                                                       (src[2] >> 6));
                vga_put_pixel((int)x, (int)y, index);
            }
        }
        return;
    }
    for (unsigned int py = 0; py < gfx_fb.height; py++) {
        unsigned int y = py * DESKTOP_GFX_HEIGHT / gfx_fb.height;
        if (y >= DESKTOP_GFX_HEIGHT) continue;
        unsigned int source_y = y * height / DESKTOP_GFX_HEIGHT;
        for (unsigned int px = 0; px < gfx_fb.width; px++) {
            unsigned int x = px * DESKTOP_GFX_WIDTH / gfx_fb.width;
            if (x >= DESKTOP_GFX_WIDTH) continue;
            unsigned int source_x = x * width / DESKTOP_GFX_WIDTH;
            const unsigned char *src = pixels + (source_y * width + source_x) * 3u;
            put_physical_pixel(px, py, pack_rgb(src[0], src[1], src[2]));
        }
    }
}
