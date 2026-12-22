#include <sys/desktop.h>
#include <sys/vga.h>
#include <sys/mouse.h>
#include <sys/keyboard.h>
#include <sys/interrupts.h>

#define DESKTOP_TASKBAR_Y 184
#define DESKTOP_WINDOW_COUNT 5

enum {
    DESKTOP_PROGRAM_MANAGER,
    DESKTOP_FILE_MANAGER,
    DESKTOP_NOTEPAD,
    DESKTOP_CONTROL_PANEL,
    DESKTOP_ABOUT
};

typedef struct {
    int x;
    int y;
    int width;
    int height;
    int open;
    int minimized;
} DesktopWindow;

static DesktopWindow windows[DESKTOP_WINDOW_COUNT];
static int z_order[DESKTOP_WINDOW_COUNT];
static int window_count;
static int active_window;
static int start_menu_open;
static int dragging_window;
static int pointer_x;
static int pointer_y;
static int previous_mouse_x;
static int previous_mouse_y;
static unsigned char previous_buttons;

static const char *window_titles[DESKTOP_WINDOW_COUNT] = {
    "Program Manager",
    "File Manager",
    "Notepad",
    "Control Panel",
    "About 1024OS"
};

static const char *taskbar_titles[DESKTOP_WINDOW_COUNT] = {
    "PROG", "FILE", "NOTE", "SYS", "INFO"
};

static int point_in_rect(int x, int y, int rx, int ry, int width, int height) {
    return x >= rx && x < rx + width && y >= ry && y < ry + height;
}

static void draw_button(int x, int y, int width, int height,
                        const char *label) {
    vga_fill_rect(x, y, width, height, 7);
    vga_fill_rect(x, y, width, 1, 15);
    vga_fill_rect(x, y, 1, height, 15);
    vga_fill_rect(x, y + height - 1, width, 1, 8);
    vga_fill_rect(x + width - 1, y, 1, height, 8);
    vga_draw_string(x + 4, y + 2, label, 0);
}

static void window_raise(int type) {
    int index = 0;
    while (index < window_count && z_order[index] != type) index++;
    if (index < window_count) {
        for (int i = index; i < window_count - 1; i++) {
            z_order[i] = z_order[i + 1];
        }
        window_count--;
    }
    z_order[window_count++] = type;
    active_window = type;
}

static void window_open(int type) {
    DesktopWindow *window = &windows[type];
    if (!window->open) {
        window->x = type == DESKTOP_PROGRAM_MANAGER ? 54 : 34;
        window->y = 20 + (type == DESKTOP_PROGRAM_MANAGER ? 0 : type * 5);
        window->width = type == DESKTOP_PROGRAM_MANAGER ? 258 : 252;
        window->height = 142;
        window->open = 1;
    }
    window->minimized = 0;
    window_raise(type);
    start_menu_open = 0;
}

static void window_minimize(int type) {
    windows[type].minimized = 1;
    active_window = -1;
    for (int i = window_count - 1; i >= 0; i--) {
        int candidate = z_order[i];
        if (windows[candidate].open && !windows[candidate].minimized) {
            active_window = candidate;
            break;
        }
    }
}

static void window_close(int type) {
    windows[type].open = 0;
    windows[type].minimized = 0;
    for (int i = 0; i < window_count; i++) {
        if (z_order[i] != type) continue;
        for (int j = i; j < window_count - 1; j++) {
            z_order[j] = z_order[j + 1];
        }
        window_count--;
        break;
    }
    active_window = window_count ? z_order[window_count - 1] : -1;
    while (active_window >= 0 && windows[active_window].minimized) {
        window_minimize(active_window);
    }
}

static void draw_window_content(int type, const DesktopWindow *window) {
    int x = window->x;
    int y = window->y;

    if (type == DESKTOP_PROGRAM_MANAGER) {
        vga_fill_rect(x + 8, y + 23, window->width - 16,
                      window->height - 31, 7);
        vga_fill_rect(x + 10, y + 25, window->width - 20, 1, 8);
        vga_draw_string(x + 16, y + 27, "Main", 0);
        draw_button(x + 17, y + 43, 102, 32, "File Manager");
        draw_button(x + 136, y + 43, 102, 32, "Notepad");
        draw_button(x + 17, y + 82, 102, 32, "Control Panel");
        draw_button(x + 136, y + 82, 102, 32, "About 1024OS");
        vga_draw_string(x + 17, y + 120, "ESC/Q exit  TAB next  M min", 8);
    } else if (type == DESKTOP_FILE_MANAGER) {
        vga_draw_string(x + 12, y + 24, "Name", 1);
        vga_draw_string(x + 128, y + 24, "Type", 1);
        vga_fill_rect(x + 10, y + 42, window->width - 20, 1, 8);
        vga_draw_string(x + 14, y + 48, "RAM Disk", 0);
        vga_draw_string(x + 132, y + 48, "RAMFS", 0);
        vga_draw_string(x + 14, y + 68, "CD-ROM", 0);
        vga_draw_string(x + 132, y + 68, "ISO9660", 0);
        vga_draw_string(x + 14, y + 88, "ATA Disk", 0);
        vga_draw_string(x + 132, y + 88, "Block", 0);
        vga_draw_string(x + 12, y + 116, "Demo view - use shell for files", 8);
    } else if (type == DESKTOP_NOTEPAD) {
        vga_fill_rect(x + 9, y + 22, window->width - 18,
                      window->height - 31, 15);
        vga_draw_string(x + 16, y + 28, "1024OS desktop experiment", 0);
        vga_draw_string(x + 16, y + 49, "VGA Mode 13h - 320x200", 0);
        vga_draw_string(x + 16, y + 70, "Drag title bars to move windows.", 0);
        vga_draw_string(x + 16, y + 91, "Use - to minimize and X to close.", 0);
    } else if (type == DESKTOP_CONTROL_PANEL) {
        vga_draw_string(x + 14, y + 27, "Display", 1);
        vga_draw_string(x + 22, y + 46, "320 x 200, 256 colors", 0);
        vga_draw_string(x + 14, y + 68, "Input", 1);
        vga_draw_string(x + 22, y + 87, "PS/2 mouse and keyboard", 0);
        vga_draw_string(x + 14, y + 109, "Experimental desktop", 8);
    } else {
        vga_draw_string(x + 16, y + 34, "1024OS", 1);
        vga_draw_string(x + 16, y + 57, "Lightweight VGA desktop test", 0);
        vga_draw_string(x + 16, y + 80, "ESC or Q returns to the shell.", 0);
        vga_draw_string(x + 16, y + 108, "No extra framebuffer allocated.", 8);
    }
}

static void draw_window(int type) {
    DesktopWindow *window = &windows[type];
    int x = window->x;
    int y = window->y;
    int width = window->width;
    int height = window->height;
    unsigned char title_color = type == active_window ? 1 : 8;

    vga_fill_rect(x + 3, y + 3, width, height, 0);
    vga_fill_rect(x, y, width, height, 7);
    vga_fill_rect(x, y, width, 1, 15);
    vga_fill_rect(x, y, 1, height, 15);
    vga_fill_rect(x, y + height - 1, width, 1, 0);
    vga_fill_rect(x + width - 1, y, 1, height, 0);
    vga_fill_rect(x + 2, y + 2, width - 4, 13, title_color);
    vga_draw_string(x + 6, y + 3, window_titles[type], 15);
    draw_button(x + width - 30, y + 3, 10, 10, "-");
    draw_button(x + width - 16, y + 3, 10, 10, "X");
    draw_window_content(type, window);
}

static void draw_desktop_icon(int y, int type, const char *label) {
    vga_fill_rect(13, y, 16, 13, 7);
    vga_fill_rect(13, y, 16, 2, 15);
    vga_fill_rect(13, y, 2, 13, 15);
    vga_fill_rect(15, y + 3, 12, 8, type == DESKTOP_FILE_MANAGER ? 14 : 1);
    vga_draw_string(4, y + 15, label, 15);
}

static void draw_start_menu(void) {
    vga_fill_rect(2, 119, 96, 64, 0);
    vga_fill_rect(3, 120, 92, 61, 7);
    vga_fill_rect(3, 120, 92, 1, 15);
    vga_fill_rect(3, 120, 1, 61, 15);
    vga_draw_string(9, 122, "Programs", 0);
    vga_draw_string(9, 134, "Files", 0);
    vga_draw_string(9, 146, "Notepad", 0);
    vga_draw_string(9, 158, "Control", 0);
    vga_draw_string(9, 170, "About", 0);
}

static void draw_taskbar(void) {
    vga_fill_rect(0, DESKTOP_TASKBAR_Y, VGA_WIDTH, 16, 7);
    vga_fill_rect(0, DESKTOP_TASKBAR_Y, VGA_WIDTH, 1, 15);
    draw_button(3, 186, 37, 12, "Start");

    int button_x = 44;
    for (int i = 0; i < window_count; i++) {
        int type = z_order[i];
        if (!windows[type].open) continue;
        draw_button(button_x, 186, 42, 12, taskbar_titles[type]);
        if (type == active_window && !windows[type].minimized) {
            vga_fill_rect(button_x + 2, 196, 38, 1, 1);
        }
        button_x += 43;
    }
    vga_draw_string(276, 188, "1024", 1);
}

static void draw_pointer_at(int x, int y) {
    for (int row = 0; row < 9; row++) {
        for (int col = 0; col <= row / 2; col++) {
            vga_xor_pixel(x + col, y + row, 0x0F);
        }
    }
}

static void desktop_draw(void) {
    vga_clear(3);
    draw_desktop_icon(15, DESKTOP_FILE_MANAGER, "Files");
    draw_desktop_icon(50, DESKTOP_NOTEPAD, "Notes");
    draw_desktop_icon(85, DESKTOP_CONTROL_PANEL, "Setup");
    draw_desktop_icon(120, DESKTOP_ABOUT, "About");

    for (int i = 0; i < window_count; i++) {
        int type = z_order[i];
        if (windows[type].open && !windows[type].minimized) draw_window(type);
    }
    draw_taskbar();
    if (start_menu_open) draw_start_menu();
}

static int window_at(int x, int y) {
    for (int i = window_count - 1; i >= 0; i--) {
        int type = z_order[i];
        DesktopWindow *window = &windows[type];
        if (window->open && !window->minimized &&
            point_in_rect(x, y, window->x, window->y,
                          window->width, window->height)) {
            return type;
        }
    }
    return -1;
}

static void desktop_click(int x, int y) {
    if (y >= DESKTOP_TASKBAR_Y) {
        if (x < 42) {
            start_menu_open = !start_menu_open;
            return;
        }
        int button = (x - 44) / 43;
        if (x >= 44 && button < window_count) {
            int type = z_order[button];
            if (windows[type].minimized || type != active_window) {
                window_open(type);
            } else {
                window_minimize(type);
            }
        }
        return;
    }

    if (start_menu_open && point_in_rect(x, y, 3, 120, 92, 61)) {
        int item = (y - 120) / 12;
        if (item == 0) window_open(DESKTOP_PROGRAM_MANAGER);
        else if (item == 1) window_open(DESKTOP_FILE_MANAGER);
        else if (item == 2) window_open(DESKTOP_NOTEPAD);
        else if (item == 3) window_open(DESKTOP_CONTROL_PANEL);
        else if (item == 4) window_open(DESKTOP_ABOUT);
        else start_menu_open = 0;
        return;
    }

    int type = window_at(x, y);
    if (type >= 0) {
        DesktopWindow *window = &windows[type];
        window_raise(type);
        if (point_in_rect(x, y, window->x + window->width - 16,
                          window->y + 3, 10, 10)) {
            window_close(type);
            dragging_window = -1;
            return;
        }
        if (point_in_rect(x, y, window->x + window->width - 30,
                          window->y + 3, 10, 10)) {
            window_minimize(type);
            dragging_window = -1;
            return;
        }
        if (y < window->y + 15) {
            dragging_window = type;
            return;
        }
        dragging_window = -1;
        if (type == DESKTOP_PROGRAM_MANAGER) {
            int relative_x = x - window->x;
            int relative_y = y - window->y;
            if (point_in_rect(relative_x, relative_y, 17, 43, 102, 32)) {
                window_open(DESKTOP_FILE_MANAGER);
            } else if (point_in_rect(relative_x, relative_y, 136, 43, 102, 32)) {
                window_open(DESKTOP_NOTEPAD);
            } else if (point_in_rect(relative_x, relative_y, 17, 82, 102, 32)) {
                window_open(DESKTOP_CONTROL_PANEL);
            } else if (point_in_rect(relative_x, relative_y, 136, 82, 102, 32)) {
                window_open(DESKTOP_ABOUT);
            }
        }
        return;
    }

    if (x < 42) {
        if (point_in_rect(x, y, 4, 15, 36, 34)) {
            window_open(DESKTOP_FILE_MANAGER);
        } else if (point_in_rect(x, y, 4, 50, 36, 34)) {
            window_open(DESKTOP_NOTEPAD);
        } else if (point_in_rect(x, y, 4, 85, 36, 34)) {
            window_open(DESKTOP_CONTROL_PANEL);
        } else if (point_in_rect(x, y, 4, 120, 36, 34)) {
            window_open(DESKTOP_ABOUT);
        }
    }
    start_menu_open = 0;
}

static void desktop_cycle_window(void) {
    if (window_count < 2) return;
    int current = 0;
    while (current < window_count && z_order[current] != active_window) current++;
    for (int step = 1; step <= window_count; step++) {
        int index = (current + step) % window_count;
        int type = z_order[index];
        if (windows[type].open && !windows[type].minimized) {
            window_raise(type);
            return;
        }
    }
}

static int desktop_handle_key(unsigned char scancode, int *running) {
    int redraw = 0;
    if (scancode == 0x01 || scancode == 0x10) {
        *running = 0;
    } else if (scancode == 0x0F) {
        int previous_active = active_window;
        desktop_cycle_window();
        redraw = active_window != previous_active;
    } else if (scancode == 0x32 && active_window >= 0) {
        window_minimize(active_window);
        redraw = 1;
    } else if (scancode == 0x1C) {
        desktop_click(pointer_x, pointer_y);
        redraw = 1;
    } else if (scancode == 0x48) {
        pointer_y -= 5;
    } else if (scancode == 0x50) {
        pointer_y += 5;
    } else if (scancode == 0x4B) {
        pointer_x -= 5;
    } else if (scancode == 0x4D) {
        pointer_x += 5;
    }

    if (pointer_x < 0) pointer_x = 0;
    if (pointer_x >= VGA_WIDTH) pointer_x = VGA_WIDTH - 1;
    if (pointer_y < 0) pointer_y = 0;
    if (pointer_y >= DESKTOP_TASKBAR_Y) pointer_y = DESKTOP_TASKBAR_Y - 1;
    return redraw;
}

void desktop_test(void) {
    for (int i = 0; i < DESKTOP_WINDOW_COUNT; i++) {
        windows[i].open = 0;
        windows[i].minimized = 0;
    }
    window_count = 0;
    active_window = -1;
    start_menu_open = 0;
    dragging_window = -1;
    previous_buttons = 0;
    mouse_get_state(&pointer_x, &pointer_y, 0);
    previous_mouse_x = pointer_x;
    previous_mouse_y = pointer_y;
    window_open(DESKTOP_PROGRAM_MANAGER);

    vga_enter_mode13h();
    int running = 1;
    int extended_scancode = 0;
    int drawn_pointer_x = pointer_x;
    int drawn_pointer_y = pointer_y;
    desktop_draw();
    draw_pointer_at(drawn_pointer_x, drawn_pointer_y);
    while (running) {
        int redraw = 0;
        int mouse_x;
        int mouse_y;
        unsigned char buttons;
        mouse_get_state(&mouse_x, &mouse_y, &buttons);
        pointer_x = mouse_x;
        pointer_y = mouse_y;

        if ((buttons & 1) && !(previous_buttons & 1)) {
            desktop_click(pointer_x, pointer_y);
            redraw = 1;
        } else if ((buttons & 1) && dragging_window >= 0) {
            DesktopWindow *window = &windows[dragging_window];
            int delta_x = pointer_x - previous_mouse_x;
            int delta_y = pointer_y - previous_mouse_y;
            window->x += delta_x;
            window->y += delta_y;
            if (window->x < 0) window->x = 0;
            if (window->x + window->width > VGA_WIDTH) {
                window->x = VGA_WIDTH - window->width;
            }
            if (window->y < 0) window->y = 0;
            if (window->y + window->height > DESKTOP_TASKBAR_Y) {
                window->y = DESKTOP_TASKBAR_Y - window->height;
            }
            redraw = delta_x != 0 || delta_y != 0;
        } else if (!(buttons & 1)) {
            dragging_window = -1;
        }
        previous_buttons = buttons;
        previous_mouse_x = pointer_x;
        previous_mouse_y = pointer_y;

        unsigned char scancode;
        while (keyboard_queue_pop(&scancode)) {
            if (scancode == 0xE0) {
                extended_scancode = 1;
                continue;
            }
            if (extended_scancode) {
                extended_scancode = 0;
                if (scancode & 0x80) continue;
            }
            if (!(scancode & 0x80)) {
                if (desktop_handle_key(scancode, &running)) redraw = 1;
            }
        }

        if (redraw) {
            draw_pointer_at(drawn_pointer_x, drawn_pointer_y);
            desktop_draw();
            draw_pointer_at(pointer_x, pointer_y);
            drawn_pointer_x = pointer_x;
            drawn_pointer_y = pointer_y;
        } else if (pointer_x != drawn_pointer_x || pointer_y != drawn_pointer_y) {
            draw_pointer_at(drawn_pointer_x, drawn_pointer_y);
            draw_pointer_at(pointer_x, pointer_y);
            drawn_pointer_x = pointer_x;
            drawn_pointer_y = pointer_y;
        }
        if (running) pit_sleep_ms(10);
    }

    vga_exit_to_text();
}
