#include <sys/desktop.h>
#include <sys/vga.h>
#include <sys/mouse.h>
#include <sys/keyboard.h>
#include <sys/interrupts.h>
#include <sys/commands.h>
#include <sys/functions.h>
#include <sys/ramfs.h>
#include <sys/sysrecurses.h>

#define DESKTOP_TASKBAR_Y 184
#define DESKTOP_WINDOW_COUNT 6
#define DESKTOP_NOTE_CAPACITY 512
#define DESKTOP_SHELL_CAPACITY 768
#define DESKTOP_SHELL_INPUT 64

enum {
    DESKTOP_PROGRAM_MANAGER,
    DESKTOP_FILE_MANAGER,
    DESKTOP_NOTEPAD,
    DESKTOP_CONTROL_PANEL,
    DESKTOP_ABOUT,
    DESKTOP_SHELL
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
static char notepad_text[DESKTOP_NOTE_CAPACITY];
static unsigned int notepad_length;
static char notepad_status[32] = "F2 saves to /ram/notes.txt";
static char shell_input[DESKTOP_SHELL_INPUT];
static unsigned int shell_input_length;
static char shell_output[DESKTOP_SHELL_CAPACITY];
static char shell_capture[DESKTOP_SHELL_CAPACITY];
static int desktop_theme;

static const char *window_titles[DESKTOP_WINDOW_COUNT] = {
    "Program Manager", "File Manager", "Notepad",
    "Control Panel", "About 1024OS", "Shell"
};

static const char *taskbar_titles[DESKTOP_WINDOW_COUNT] = {
    "PROG", "FILE", "NOTE", "SYS", "INFO", "SH"
};

static void desktop_apply_theme(void) {
    if (desktop_theme) {
        vga_set_palette_entry(1, 0, 96, 72);
        vga_set_palette_entry(3, 32, 48, 40);
        vga_set_palette_entry(8, 24, 48, 40);
    } else {
        vga_set_palette_entry(1, 0, 0, 170);
        vga_set_palette_entry(3, 0, 0, 170);
        vga_set_palette_entry(8, 85, 85, 85);
    }
}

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
        if (type == DESKTOP_NOTEPAD && !notepad_length) {
            unsigned int loaded_size;
            if (ramfs_read_file("notes.txt", notepad_text,
                                sizeof(notepad_text), &loaded_size) == 0) {
                notepad_length = loaded_size;
                notepad_status[0] = '\0';
            }
        }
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
        draw_button(x + 136, y + 43, 102, 32, "Shell");
        draw_button(x + 17, y + 82, 102, 32, "Notepad");
        draw_button(x + 136, y + 82, 102, 32, "Control Panel");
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
        unsigned int line_count = 0;
        for (unsigned int i = 0; i < notepad_length; i++) {
            if (notepad_text[i] == '\n') line_count++;
        }
        if (notepad_length) line_count++;
        unsigned int first_line = line_count > 6 ? line_count - 6 : 0;
        unsigned int line = 0;
        unsigned int row = 0;
        char text_line[30];
        unsigned int col = 0;
        for (unsigned int i = 0; i <= notepad_length && row < 6; i++) {
            char character = i < notepad_length ? notepad_text[i] : '\n';
            if (character == '\n' || col == sizeof(text_line) - 1) {
                if (line >= first_line) {
                    text_line[col] = '\0';
                    vga_draw_string(x + 14, y + 27 + (int)row * 16,
                                    text_line, 0);
                    row++;
                }
                col = 0;
                line++;
                if (character != '\n' && i < notepad_length) {
                    text_line[col++] = character;
                }
            } else if (character >= 32 && character <= 126) {
                text_line[col++] = character;
            }
        }
        vga_draw_string(x + 14, y + 119, notepad_status, 1);
    } else if (type == DESKTOP_CONTROL_PANEL) {
        vga_draw_string(x + 14, y + 27, "Display", 1);
        vga_draw_string(x + 22, y + 44, "320x200 / 8 bpp (Mode 13h)", 0);
        vga_draw_string(x + 14, y + 62, "Theme", 1);
        draw_button(x + 20, y + 77, 100, 17,
                    desktop_theme ? "Green" : "Classic blue");
        vga_draw_string(x + 14, y + 100, "Keyboard", 1);
        draw_button(x + 100, y + 96, 70, 17,
                    keyboard_get_layout());
        vga_draw_string(x + 14, y + 119, "Other VGA modes unsupported", 8);
    } else if (type == DESKTOP_ABOUT) {
        vga_draw_string(x + 16, y + 34, "1024OS", 1);
        vga_draw_string(x + 16, y + 57, "Lightweight VGA desktop test", 0);
        vga_draw_string(x + 16, y + 80, "ESC or Q returns to the shell.", 0);
        vga_draw_string(x + 16, y + 108, "No extra framebuffer allocated.", 8);
    } else if (type == DESKTOP_SHELL) {
        vga_fill_rect(x + 9, y + 22, window->width - 18,
                      window->height - 31, 0);
        unsigned int line_starts[7];
        unsigned int line_count = 0;
        line_starts[line_count++] = 0;
        for (unsigned int i = 0; shell_output[i]; i++) {
            if (shell_output[i] == '\n' || i - line_starts[line_count - 1] >= 28) {
                if (line_count < 7) line_starts[line_count++] = i + 1;
                else {
                    for (int j = 0; j < 6; j++) line_starts[j] = line_starts[j + 1];
                    line_starts[6] = i + 1;
                }
            }
        }
        for (unsigned int row = 0; row < line_count && row < 6; row++) {
            unsigned int start = line_starts[row];
            char output_line[29];
            unsigned int column = 0;
            while (shell_output[start] && shell_output[start] != '\n' &&
                   column < sizeof(output_line) - 1) {
                output_line[column++] = shell_output[start++];
            }
            output_line[column] = '\0';
            vga_draw_string(x + 12, y + 24 + (int)row * 16, output_line, 10);
        }
        vga_draw_string(x + 12, y + 119, "> ", 14);
        unsigned int input_start = shell_input_length > 25
                                       ? shell_input_length - 25 : 0;
        vga_draw_string(x + 28, y + 119, shell_input + input_start, 15);
        vga_fill_rect(x + 28 + (int)(shell_input_length - input_start) * 8,
                      y + 134, 6, 1, 15);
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
    vga_fill_rect(2, 107, 96, 76, 0);
    vga_fill_rect(3, 108, 92, 73, 7);
    vga_fill_rect(3, 120, 92, 1, 15);
    vga_fill_rect(3, 108, 1, 73, 15);
    vga_draw_string(9, 110, "Programs", 0);
    vga_draw_string(9, 122, "Files", 0);
    vga_draw_string(9, 134, "Notepad", 0);
    vga_draw_string(9, 146, "Control", 0);
    vga_draw_string(9, 158, "About", 0);
    vga_draw_string(9, 170, "Shell", 0);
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
    vga_draw_string(270, 188, "1024OS", 1);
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
    draw_desktop_icon(155, DESKTOP_SHELL, "Shell");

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

    if (start_menu_open && point_in_rect(x, y, 3, 108, 92, 73)) {
        int item = (y - 108) / 12;
        if (item == 0) window_open(DESKTOP_PROGRAM_MANAGER);
        else if (item == 1) window_open(DESKTOP_FILE_MANAGER);
        else if (item == 2) window_open(DESKTOP_NOTEPAD);
        else if (item == 3) window_open(DESKTOP_CONTROL_PANEL);
        else if (item == 4) window_open(DESKTOP_ABOUT);
        else if (item == 5) window_open(DESKTOP_SHELL);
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
                window_open(DESKTOP_SHELL);
            } else if (point_in_rect(relative_x, relative_y, 17, 82, 102, 32)) {
                window_open(DESKTOP_NOTEPAD);
            } else if (point_in_rect(relative_x, relative_y, 136, 82, 102, 32)) {
                window_open(DESKTOP_CONTROL_PANEL);
            }
        } else if (type == DESKTOP_CONTROL_PANEL) {
            int relative_x = x - window->x;
            int relative_y = y - window->y;
            if (point_in_rect(relative_x, relative_y, 20, 77, 100, 17)) {
                desktop_theme = !desktop_theme;
                desktop_apply_theme();
            } else if (point_in_rect(relative_x, relative_y, 100, 96, 70, 17)) {
                keyboard_set_layout(strcmp(keyboard_get_layout(), "us") == 0
                                        ? "es" : "us");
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
        } else if (point_in_rect(x, y, 4, 155, 36, 28)) {
            window_open(DESKTOP_SHELL);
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

static void desktop_append_shell_output(const char *text) {
    unsigned int length = 0;
    while (shell_output[length]) length++;
    while (*text && length + 1 < sizeof(shell_output)) {
        shell_output[length++] = *text++;
    }
    shell_output[length] = '\0';
}

static void desktop_execute_shell_line(void) {
    if (!shell_input_length) return;
    shell_input[shell_input_length] = '\0';
    desktop_append_shell_output("> ");
    desktop_append_shell_output(shell_input);
    desktop_append_shell_output("\n");
    unsigned int captured = 0;
    print_set_capture(shell_capture, sizeof(shell_capture), &captured);
    char command[DESKTOP_SHELL_INPUT];
    for (unsigned int i = 0; i <= shell_input_length; i++) {
        command[i] = shell_input[i];
    }
    (void)parse_and_execute_single(command);
    print_set_capture(0, 0, 0);
    desktop_append_shell_output(shell_capture);
    if (captured && shell_capture[captured - 1] != '\n')
        desktop_append_shell_output("\n");
    shell_input_length = 0;
    shell_input[0] = '\0';
}

static int desktop_handle_key(unsigned char scancode, int extended,
                              int *running) {
    int redraw = 0;
    if (scancode == 0x2A || scancode == 0x36) {
        shift_pressed = 1;
    } else if (scancode == 0xAA || scancode == 0xB6) {
        shift_pressed = 0;
    } else if (scancode == 0x01 ||
               (!extended && scancode == 0x10 &&
                active_window != DESKTOP_NOTEPAD &&
                active_window != DESKTOP_SHELL)) {
        *running = 0;
    } else if (scancode == 0x0F) {
        int previous_active = active_window;
        desktop_cycle_window();
        redraw = active_window != previous_active;
    } else if (scancode == 0x32 && active_window >= 0 &&
               active_window != DESKTOP_NOTEPAD &&
               active_window != DESKTOP_SHELL) {
        window_minimize(active_window);
        redraw = 1;
    } else if (scancode == 0x1C) {
        if (active_window == DESKTOP_SHELL) {
            desktop_execute_shell_line();
            redraw = 1;
        } else if (active_window == DESKTOP_NOTEPAD) {
            if (notepad_length + 1 < sizeof(notepad_text)) {
                notepad_text[notepad_length++] = '\n';
                notepad_text[notepad_length] = '\0';
                notepad_status[0] = '*';
                notepad_status[1] = ' ';
                notepad_status[2] = 'u';
                notepad_status[3] = 'n';
                notepad_status[4] = 's';
                notepad_status[5] = 'a';
                notepad_status[6] = 'v';
                notepad_status[7] = 'e';
                notepad_status[8] = 'd';
                notepad_status[9] = '\0';
            }
            redraw = 1;
        } else {
            desktop_click(pointer_x, pointer_y);
            redraw = 1;
        }
    } else if (!extended && active_window == DESKTOP_NOTEPAD &&
               scancode == 0x3C) {
        if (ramfs_write("notes.txt", notepad_text) == 0) {
            notepad_status[0] = '\0';
        } else {
            notepad_status[0] = 'S'; notepad_status[1] = 'a';
            notepad_status[2] = 'v'; notepad_status[3] = 'e';
            notepad_status[4] = ' '; notepad_status[5] = 'e';
            notepad_status[6] = 'r'; notepad_status[7] = 'r';
            notepad_status[8] = 'o'; notepad_status[9] = 'r';
            notepad_status[10] = '\0';
        }
        redraw = 1;
    } else if (!extended && active_window == DESKTOP_NOTEPAD &&
               scancode == 0x0E) {
        if (notepad_length) notepad_text[--notepad_length] = '\0';
        notepad_status[0] = '*';
        notepad_status[1] = ' ';
        notepad_status[2] = 'u';
        notepad_status[3] = 'n';
        notepad_status[4] = 's';
        notepad_status[5] = 'a';
        notepad_status[6] = 'v';
        notepad_status[7] = 'e';
        notepad_status[8] = 'd';
        notepad_status[9] = '\0';
        redraw = 1;
    } else if (!extended && active_window == DESKTOP_NOTEPAD &&
               scancode == 0x1C) {
        if (notepad_length + 1 < sizeof(notepad_text)) {
            notepad_text[notepad_length++] = '\n';
            notepad_text[notepad_length] = '\0';
        }
        redraw = 1;
    } else if (!extended && active_window == DESKTOP_SHELL &&
               scancode == 0x0E) {
        if (shell_input_length) shell_input[--shell_input_length] = '\0';
        redraw = 1;
    } else if (scancode == 0x48) {
        pointer_y -= 5;
    } else if (scancode == 0x50) {
        pointer_y += 5;
    } else if (scancode == 0x4B) {
        pointer_x -= 5;
    } else if (scancode == 0x4D) {
        pointer_x += 5;
    } else if (active_window == DESKTOP_NOTEPAD &&
               notepad_length + 1 < sizeof(notepad_text)) {
        char character = get_ascii(scancode, shift_pressed);
        if (character >= 32 && character <= 126) {
            notepad_text[notepad_length++] = character;
            notepad_text[notepad_length] = '\0';
            notepad_status[0] = '*';
            notepad_status[1] = ' ';
            notepad_status[2] = 'u';
            notepad_status[3] = 'n';
            notepad_status[4] = 's';
            notepad_status[5] = 'a';
            notepad_status[6] = 'v';
            notepad_status[7] = 'e';
            notepad_status[8] = 'd';
            notepad_status[9] = '\0';
            redraw = 1;
        }
    } else if (active_window == DESKTOP_SHELL &&
               shell_input_length + 1 < sizeof(shell_input)) {
        char character = get_ascii(scancode, shift_pressed);
        if (character >= 32 && character <= 126) {
            shell_input[shell_input_length++] = character;
            shell_input[shell_input_length] = '\0';
            redraw = 1;
        }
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
    shell_output[0] = '\0';
    desktop_append_shell_output("1024OS desktop shell. Type help.\n");

    vga_enter_mode13h();
    desktop_apply_theme();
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
            if (scancode == 0xAA || scancode == 0xB6) {
                desktop_handle_key(scancode, 0, &running);
                continue;
            }
            if (scancode == 0xE0) {
                extended_scancode = 1;
                continue;
            }
            if (extended_scancode) {
                extended_scancode = 0;
                if (scancode & 0x80) continue;
                if (desktop_handle_key(scancode, 1, &running)) redraw = 1;
                continue;
            }
            if (!(scancode & 0x80)) {
                if (desktop_handle_key(scancode, 0, &running)) {
                    redraw = 1;
                }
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
