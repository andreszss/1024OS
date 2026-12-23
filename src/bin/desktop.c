#include <arch/interrupts.h>
#include <arch/sysrecurses.h>
#include <drivers/desktop_gfx.h>
#include <drivers/fb.h>
#include <drivers/keyboard.h>
#include <drivers/mouse.h>
#include <drivers/vga.h>
#include <fs/ramfs.h>
#include <fs/vfs.h>
#include <lib/functions.h>
#include <lib/png.h>
#include <mm/heap.h>
#include <shell/commands.h>
#include "syscall.h"

#define DESKTOP_TASKBAR_Y 180
#define DESKTOP_WINDOW_COUNT 6
#define DESKTOP_NOTE_CAPACITY 512
#define DESKTOP_SHELL_CAPACITY 768
#define DESKTOP_SHELL_INPUT 64
#define DESKTOP_SHELL_HISTORY_SIZE 8
#define DESKTOP_SHELL_COLUMNS 32
#define DESKTOP_SHELL_ROWS 11
#define DESKTOP_FM_ENTRY_COUNT 32
#define DESKTOP_FM_NAME_SIZE 256
#define DESKTOP_FM_VISIBLE_ROWS 9
#define DESKTOP_FM_PREVIEW_SIZE 270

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
static char notepad_status[32] = "F2 saves to /tmp/notes.txt";
static char shell_input[DESKTOP_SHELL_INPUT];
static unsigned int shell_input_length;
static char shell_history[DESKTOP_SHELL_HISTORY_SIZE][DESKTOP_SHELL_INPUT];
static unsigned int shell_history_count;
static unsigned int shell_history_position;
static char shell_history_draft[DESKTOP_SHELL_INPUT];
static int shell_history_has_draft;
static char shell_output[DESKTOP_SHELL_CAPACITY];
static char shell_capture[DESKTOP_SHELL_CAPACITY];
static int desktop_theme;
static unsigned char *wallpaper_pixels;
static char wallpaper_message[32] = "None";

typedef struct {
    unsigned char *pixels;
    unsigned int width;
    unsigned int height;
} WallpaperDecodeContext;

typedef struct {
    char name[DESKTOP_FM_NAME_SIZE];
    int is_dir;
} DesktopFileEntry;

static char file_manager_path[160] = "/";
static DesktopFileEntry file_manager_entries[DESKTOP_FM_ENTRY_COUNT];
static unsigned int file_manager_entry_count;
static int file_manager_entries_truncated;
static unsigned int file_manager_selection;
static unsigned int file_manager_scroll;
static int file_manager_mouse_selection = -1;
static char file_manager_history[8][160];
static unsigned int file_manager_history_count;
static int file_manager_preview_active;
static char file_manager_preview[DESKTOP_FM_PREVIEW_SIZE + 1];
static unsigned int file_manager_preview_size;
static char file_manager_status[48] = "Enter: open  W: wallpaper";

static const char *window_titles[DESKTOP_WINDOW_COUNT] = {
    "Program Manager", "File Manager", "Notepad", "Control Panel", "About 1024OS", "Shell"};

static const char *taskbar_titles[DESKTOP_WINDOW_COUNT] = {"PRG", "FIL", "NOT", "SYS", "INF", "SH"};

static int file_manager_load_directory(void);
static void file_manager_open_selection(void);
static void file_manager_parent(void);
static void file_manager_back(void);
static void file_manager_select(int delta);
static int file_manager_set_wallpaper(void);

static void format_display_info(char *output, unsigned int capacity) {
    unsigned int width = 0, height = 0;
    unsigned char bpp = 0;
    fb_get_info(&width, &height, &bpp);
    if (!fb_is_active()) {
        strcpy(output, "320x200 VGA");
        return;
    }

    char digits[12];
    unsigned int values[3] = {width, height, bpp};
    unsigned int out = 0;
    for (unsigned int part = 0; part < 3 && out + 1 < capacity; part++) {
        unsigned int value = values[part];
        unsigned int count = 0;
        do {
            digits[count++] = (char)('0' + value % 10u);
            value /= 10u;
        } while (value && count < sizeof(digits));
        while (count && out + 1 < capacity) output[out++] = digits[--count];
        if (part < 2 && out + 1 < capacity) output[out++] = part == 0 ? 'x' : ' ';
        if (part == 2 && out + 3 < capacity) {
            output[out++] = 'b';
            output[out++] = 'p';
            output[out++] = 'p';
        }
    }
    output[out] = '\0';
}

static int wallpaper_read_at(void *context, unsigned int offset, unsigned char *buffer,
                             unsigned int length) {
    return vfs_read_file_at((const char *)context, offset, buffer, length);
}

static int wallpaper_store_row(unsigned int row, unsigned int width, unsigned int height,
                               unsigned char color_type, const unsigned char *pixels,
                               void *context) {
    WallpaperDecodeContext *target = (WallpaperDecodeContext *)context;
    unsigned int channels = color_type == 6 ? 4u : 3u;
    unsigned int first_y = row * target->height / height;
    unsigned int end_y = (row + 1u) * target->height / height;
    for (unsigned int y = first_y; y < end_y; y++) {
        for (unsigned int x = 0; x < target->width; x++) {
            unsigned int source_x = x * width / target->width;
            const unsigned char *src = pixels + source_x * channels;
            unsigned int alpha = channels == 4 ? src[3] : 255u;
            unsigned char *dst = target->pixels + (y * target->width + x) * 3u;
            dst[0] = (unsigned char)((src[0] * alpha + 16u * (255u - alpha)) / 255u);
            dst[1] = (unsigned char)((src[1] * alpha + 56u * (255u - alpha)) / 255u);
            dst[2] = (unsigned char)((src[2] * alpha + 112u * (255u - alpha)) / 255u);
        }
    }
    return 1;
}

static int desktop_set_wallpaper(const char *path) {
    if (strcmp(path, "off") == 0) {
        if (wallpaper_pixels) kfree(wallpaper_pixels);
        wallpaper_pixels = 0;
        strcpy(wallpaper_message, "None");
        return 0;
    }
    unsigned int file_size;
    if (vfs_get_file_size(path, &file_size) != 0 || !file_size) return -1;
    unsigned char *candidate = (unsigned char *)kmalloc(320u * 180u * 3u);
    if (!candidate) return -1;
    WallpaperDecodeContext context = {candidate, 320u, 180u};
    unsigned int image_width, image_height;
    if (png_decode(wallpaper_read_at, (void *)path, file_size, wallpaper_store_row, &context,
                   &image_width, &image_height) != 0) {
        kfree(candidate);
        return -1;
    }
    if (wallpaper_pixels) kfree(wallpaper_pixels);
    wallpaper_pixels = candidate;
    strcpy(wallpaper_message, "Loaded");
    return 0;
}

static void file_manager_add_entry(const char *name, int is_dir, void *context) {
    (void)context;
    if (file_manager_entry_count >= DESKTOP_FM_ENTRY_COUNT) {
        file_manager_entries_truncated = 1;
        return;
    }
    DesktopFileEntry *entry = &file_manager_entries[file_manager_entry_count++];
    unsigned int i = 0;
    while (name[i] && i + 1 < sizeof(entry->name)) {
        entry->name[i] = name[i];
        i++;
    }
    entry->name[i] = '\0';
    entry->is_dir = is_dir;
}

static unsigned int file_manager_string_length(const char *text) {
    unsigned int length = 0;
    while (text[length]) length++;
    return length;
}

static unsigned int file_manager_append_number(char *output, unsigned int value) {
    char digits[10];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && count < sizeof(digits));
    for (unsigned int i = 0; i < count; i++) output[i] = digits[count - i - 1];
    return count;
}

static int file_manager_load_directory(void) {
    file_manager_entry_count = 0;
    file_manager_entries_truncated = 0;
    file_manager_selection = 0;
    file_manager_scroll = 0;
    file_manager_mouse_selection = -1;
    file_manager_preview_active = 0;
    if (strcmp(file_manager_path, "/") == 0) {
        file_manager_add_entry("root", 1, 0);
        file_manager_add_entry("media/cdrom", 1, 0);
        file_manager_add_entry("mnt/disk", 1, 0);
        strcpy(file_manager_status, "Enter: open  W: wallpaper");
        return 0;
    }
    if (vfs_visit_directory(file_manager_path, file_manager_add_entry, 0) != 0) {
        strcpy(file_manager_status, "Device or directory unavailable");
        return -1;
    }
    if (file_manager_entry_count) {
        strcpy(file_manager_status, file_manager_entries_truncated ? "First 32 entries shown"
                                                                  : "Enter: open  W: wallpaper");
    } else {
        strcpy(file_manager_status, "Empty directory");
    }
    return 0;
}

static int file_manager_selected_path(char *path, unsigned int capacity) {
    if (file_manager_selection >= file_manager_entry_count || !capacity) return -1;
    unsigned int length = 0;
    while (file_manager_path[length] && length + 1 < capacity) {
        path[length] = file_manager_path[length];
        length++;
    }
    if (file_manager_path[length]) return -1;
    if (length > 1 && path[length - 1] == '/') {
        length--;
    } else if (!(length == 1 && path[0] == '/')) {
        if (length + 1 >= capacity) return -1;
        path[length++] = '/';
    }
    const char *name = file_manager_entries[file_manager_selection].name;
    for (unsigned int i = 0; name[i]; i++) {
        if (length + 1 >= capacity) return -1;
        path[length++] = name[i];
    }
    path[length] = '\0';
    return 0;
}

static int file_manager_is_png(const char *name) {
    unsigned int length = 0;
    while (name[length]) length++;
    if (length < 4) return 0;
    const char *extension = name + length - 4;
    return extension[0] == '.' &&
           (extension[1] == 'p' || extension[1] == 'P') &&
           (extension[2] == 'n' || extension[2] == 'N') &&
           (extension[3] == 'g' || extension[3] == 'G');
}

static int file_manager_set_wallpaper(void) {
    if (file_manager_selection >= file_manager_entry_count ||
        file_manager_entries[file_manager_selection].is_dir ||
        !file_manager_is_png(file_manager_entries[file_manager_selection].name)) {
        strcpy(file_manager_status, "Select a PNG image first");
        return -1;
    }
    char path[160];
    if (file_manager_selected_path(path, sizeof(path)) != 0 ||
        desktop_set_wallpaper(path) != 0) {
        strcpy(file_manager_status, "PNG load failed; unchanged");
        return -1;
    }
    strcpy(file_manager_status, "Wallpaper updated");
    return 0;
}

static void file_manager_open_selection(void) {
    if (file_manager_selection >= file_manager_entry_count) return;
    DesktopFileEntry *entry = &file_manager_entries[file_manager_selection];
    char path[160];
    if (file_manager_selected_path(path, sizeof(path)) != 0) {
        strcpy(file_manager_status, "Path is too long");
        return;
    }
    if (entry->is_dir) {
        char old_path[sizeof(file_manager_path)];
        strcpy(old_path, file_manager_path);
        if (file_manager_string_length(path) >= sizeof(file_manager_path)) {
            strcpy(file_manager_status, "Path is too long");
            return;
        }
        strcpy(file_manager_path, path);
        if (file_manager_load_directory() == 0) {
            if (file_manager_history_count == sizeof(file_manager_history) /
                                                 sizeof(file_manager_history[0])) {
                for (unsigned int i = 1; i < file_manager_history_count; i++) {
                    strcpy(file_manager_history[i - 1], file_manager_history[i]);
                }
                file_manager_history_count--;
            }
            strcpy(file_manager_history[file_manager_history_count++], old_path);
        } else {
            strcpy(file_manager_path, old_path);
            file_manager_load_directory();
        }
        return;
    }

    file_manager_preview[0] = '\0';
    file_manager_preview_size = 0;
    file_manager_preview_active = 1;
    if (file_manager_is_png(entry->name)) {
        strcpy(file_manager_preview, "PNG image. Press W to set as wallpaper.");
        file_manager_preview_size = file_manager_string_length(file_manager_preview);
        strcpy(file_manager_status, "W: set wallpaper  Backspace: list");
        return;
    }

    unsigned int size;
    if (vfs_get_file_size(path, &size) != 0 || !size) {
        strcpy(file_manager_preview, "Preview unavailable (unsupported device or empty file).");
        file_manager_preview_size = file_manager_string_length(file_manager_preview);
        strcpy(file_manager_status, "Backspace: return to list");
        return;
    }
    unsigned int amount = size < DESKTOP_FM_PREVIEW_SIZE ? size : DESKTOP_FM_PREVIEW_SIZE;
    if (vfs_read_file_at(path, 0, (unsigned char *)file_manager_preview, amount) != 0) {
        strcpy(file_manager_preview, "Preview unavailable for this file.");
        file_manager_preview_size = file_manager_string_length(file_manager_preview);
        strcpy(file_manager_status, "Backspace: return to list");
        return;
    }
    file_manager_preview[amount] = '\0';
    file_manager_preview_size = amount;
    strcpy(file_manager_status, size > amount ? "First 270 bytes  Backspace: list"
                                              : "Backspace: return to list");
}

static void file_manager_parent(void) {
    if (strcmp(file_manager_path, "/") == 0) return;
    char old_path[sizeof(file_manager_path)];
    strcpy(old_path, file_manager_path);
    unsigned int length = 0;
    while (file_manager_path[length]) length++;
    while (length && file_manager_path[length - 1] != '/') length--;
    if (length <= 1) {
        strcpy(file_manager_path, "/");
    } else {
        file_manager_path[length - 1] = '\0';
    }
    if (file_manager_load_directory() != 0) {
        strcpy(file_manager_path, old_path);
        file_manager_load_directory();
        return;
    }
    if (file_manager_history_count == sizeof(file_manager_history) /
                                         sizeof(file_manager_history[0])) {
        for (unsigned int i = 1; i < file_manager_history_count; i++) {
            strcpy(file_manager_history[i - 1], file_manager_history[i]);
        }
        file_manager_history_count--;
    }
    strcpy(file_manager_history[file_manager_history_count++], old_path);
}

static void file_manager_back(void) {
    if (file_manager_preview_active) {
        file_manager_preview_active = 0;
        file_manager_mouse_selection = -1;
        strcpy(file_manager_status, "Enter: open  W: wallpaper");
        return;
    }
    if (!file_manager_history_count) {
        file_manager_parent();
        return;
    }
    char target[sizeof(file_manager_path)];
    strcpy(target, file_manager_history[--file_manager_history_count]);
    strcpy(file_manager_path, target);
    file_manager_load_directory();
}

static void file_manager_select(int delta) {
    if (!file_manager_entry_count) return;
    int selected = (int)file_manager_selection + delta;
    if (selected < 0) selected = 0;
    if (selected >= (int)file_manager_entry_count) selected = (int)file_manager_entry_count - 1;
    file_manager_selection = (unsigned int)selected;
    if (file_manager_selection < file_manager_scroll) {
        file_manager_scroll = file_manager_selection;
    } else if (file_manager_selection >= file_manager_scroll + DESKTOP_FM_VISIBLE_ROWS) {
        file_manager_scroll = file_manager_selection - DESKTOP_FM_VISIBLE_ROWS + 1;
    }
}

static void desktop_fill_rect(int x, int y, int width, int height, unsigned char color) {
    if (!fb_is_active()) {
        vga_fill_rect(x, y, width, height, color);
        return;
    }
    desktop_gfx_fill_rect(x, y, width, height, color);
}

static void desktop_xor_pixel(int x, int y, unsigned char color) {
    if (!fb_is_active()) {
        vga_xor_pixel(x, y, color);
        return;
    }
    desktop_gfx_xor_pixel(x, y, color);
}

static void desktop_set_palette_entry(unsigned char index, unsigned char red, unsigned char green,
                                      unsigned char blue) {
    desktop_gfx_set_palette_entry(index, red, green, blue);
}

static void desktop_draw_string_small(int x, int y, const char *text, unsigned char color) {
    desktop_gfx_draw_string(x, y, text, color);
}

#define vga_fill_rect desktop_fill_rect
#define vga_xor_pixel desktop_xor_pixel
#define vga_set_palette_entry desktop_set_palette_entry
#define vga_draw_string_small desktop_draw_string_small

static void desktop_apply_theme(void) {
    if (desktop_theme) {
        vga_set_palette_entry(1, 0, 72, 0);
        vga_set_palette_entry(3, 24, 80, 40);
        vga_set_palette_entry(8, 48, 48, 48);
    } else {
        vga_set_palette_entry(1, 0, 0, 128);
        vga_set_palette_entry(3, 0, 112, 128);
        vga_set_palette_entry(8, 80, 80, 80);
    }
}

static void desktop_restore_palette(void) {
    desktop_set_palette_entry(1, 0, 0, 170);
    desktop_set_palette_entry(3, 0, 170, 170);
    desktop_set_palette_entry(8, 85, 85, 85);
}

static int point_in_rect(int x, int y, int rx, int ry, int width, int height) {
    return x >= rx && x < rx + width && y >= ry && y < ry + height;
}

static void draw_button(int x, int y, int width, int height, const char *label) {
    vga_fill_rect(x, y, width, height, 7);
    vga_fill_rect(x, y, width, 1, 15);
    vga_fill_rect(x, y, 1, height, 15);
    vga_fill_rect(x, y + height - 1, width, 1, 8);
    vga_fill_rect(x + width - 1, y, 1, height, 8);
    vga_draw_string_small(x + 4, y + (height - 8) / 2, label, 0);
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
        window->x = type == DESKTOP_SHELL || type == DESKTOP_FILE_MANAGER
                        ? 18
                        : type == DESKTOP_PROGRAM_MANAGER ? 54 : 34;
        window->y = type == DESKTOP_SHELL || type == DESKTOP_FILE_MANAGER
                        ? 8
                        : type == DESKTOP_PROGRAM_MANAGER ? 10 : 12 + type * 4;
        window->width = type == DESKTOP_SHELL || type == DESKTOP_FILE_MANAGER
                            ? 284
                            : type == DESKTOP_PROGRAM_MANAGER ? 258 : 252;
        window->height = type == DESKTOP_SHELL || type == DESKTOP_FILE_MANAGER ? 164 : 142;
        window->open = 1;
        if (type == DESKTOP_FILE_MANAGER) {
            file_manager_preview_active = 0;
            file_manager_load_directory();
        }
        if (type == DESKTOP_NOTEPAD && !notepad_length) {
            unsigned int loaded_size;
            if (ramfs_read_file("notes.txt", notepad_text, sizeof(notepad_text), &loaded_size) ==
                0) {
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

static void shell_draw_output_line(int row, unsigned int first_row, const char *line, int x,
                                   int y) {
    if (row >= (int)first_row && row < (int)first_row + DESKTOP_SHELL_ROWS) {
        vga_draw_string_small(x, y + (row - (int)first_row) * 9, line, 10);
    }
}

static void shell_draw_output(const DesktopWindow *window) {
    char line[DESKTOP_SHELL_COLUMNS + 1];
    unsigned int total_rows = 0;
    unsigned int column = 0;
    for (unsigned int i = 0; shell_output[i]; i++) {
        if (shell_output[i] == '\n') {
            total_rows++;
            column = 0;
        } else if (column == DESKTOP_SHELL_COLUMNS) {
            total_rows++;
            column = 1;
        } else {
            column++;
        }
    }
    if (column || !total_rows) total_rows++;

    unsigned int first_row = total_rows > DESKTOP_SHELL_ROWS ? total_rows - DESKTOP_SHELL_ROWS : 0;
    int row = 0;
    column = 0;
    int text_x = window->x + 10;
    int text_y = window->y + 34;
    for (unsigned int i = 0; shell_output[i]; i++) {
        char character = shell_output[i];
        if (character == '\n' || column == DESKTOP_SHELL_COLUMNS) {
            line[column] = '\0';
            shell_draw_output_line(row++, first_row, line, text_x, text_y);
            column = 0;
            if (character == '\n') continue;
        }
        line[column++] = character;
    }
    if (column || !row) {
        line[column] = '\0';
        shell_draw_output_line(row, first_row, line, text_x, text_y);
    }

    int track_y = text_y;
    int track_height = DESKTOP_SHELL_ROWS * 9 - 2;
    int thumb_height = total_rows > DESKTOP_SHELL_ROWS
                           ? (int)(track_height * DESKTOP_SHELL_ROWS / total_rows)
                           : track_height;
    if (thumb_height < 7) thumb_height = 7;
    int scroll_range = total_rows > DESKTOP_SHELL_ROWS ? (int)(total_rows - DESKTOP_SHELL_ROWS) : 0;
    int thumb_y = scroll_range
                      ? track_y + (track_height - thumb_height) * (int)first_row / scroll_range
                      : track_y;
    vga_fill_rect(window->x + window->width - 11, track_y, 3, track_height, 8);
    vga_fill_rect(window->x + window->width - 12, thumb_y, 5, thumb_height, 15);
}

static void file_manager_draw(const DesktopWindow *window) {
    int x = window->x;
    int y = window->y;
    char shown_path[35];
    unsigned int path_length = file_manager_string_length(file_manager_path);
    const char *path_start = path_length > 33 ? file_manager_path + path_length - 33
                                              : file_manager_path;
    unsigned int shown_length = file_manager_string_length(path_start);
    for (unsigned int i = 0; i < shown_length; i++) shown_path[i] = path_start[i];
    shown_path[shown_length] = '\0';

    vga_draw_string_small(x + 9, y + 23, shown_path, 0);
    if (file_manager_preview_active) {
        draw_button(x + 8, y + 31, 40, 14, "Back");
        if (file_manager_selection < file_manager_entry_count &&
            file_manager_is_png(file_manager_entries[file_manager_selection].name)) {
            draw_button(x + 53, y + 31, 56, 14, "Set PNG");
        }
        vga_fill_rect(x + 8, y + 49, window->width - 16, 1, 8);
        char line[31];
        unsigned int offset = 0;
        unsigned int row = 0;
        unsigned int column = 0;
        while (offset < file_manager_preview_size && row < 9) {
            unsigned char character = (unsigned char)file_manager_preview[offset++];
            if (character == '\n' || column == 30) {
                line[column] = '\0';
                vga_draw_string_small(x + 10, y + 54 + (int)row * 10, line, 0);
                row++;
                column = 0;
                if (character == '\n') continue;
            }
            if (character == '\r') continue;
            line[column++] = character >= 32 && character <= 126 ? (char)character : '.';
        }
        if (column && row < 9) {
            line[column] = '\0';
            vga_draw_string_small(x + 10, y + 54 + (int)row * 10, line, 0);
        }
        vga_draw_string_small(x + 9, y + 147, file_manager_status, 8);
        return;
    }

    draw_button(x + 8, y + 31, 40, 14, "Back");
    draw_button(x + 53, y + 31, 48, 14, "Parent");
    vga_draw_string_small(x + 10, y + 50, "Name", 1);
    vga_draw_string_small(x + 199, y + 50, "Kind", 1);
    vga_fill_rect(x + 8, y + 59, window->width - 16, 1, 8);
    for (unsigned int row = 0; row < DESKTOP_FM_VISIBLE_ROWS; row++) {
        unsigned int index = file_manager_scroll + row;
        if (index >= file_manager_entry_count) break;
        int row_y = y + 61 + (int)row * 9;
        DesktopFileEntry *entry = &file_manager_entries[index];
        unsigned char color = index == file_manager_selection ? 1 : 7;
        unsigned char text_color = index == file_manager_selection ? 15 : 0;
        vga_fill_rect(x + 8, row_y, window->width - 16, 9, color);
        char name[23];
        unsigned int i = 0;
        while (entry->name[i] && i + 1 < sizeof(name)) {
            name[i] = entry->name[i];
            i++;
        }
        name[i] = '\0';
        vga_draw_string_small(x + 10, row_y + 1, name, text_color);
        const char *kind = entry->is_dir ? "DIR" : "FILE";
        if (strcmp(file_manager_path, "/") == 0) {
            if (strcmp(entry->name, "root") == 0) kind = "RAMFS";
            else if (strcmp(entry->name, "media/cdrom") == 0) kind = "ISO9660";
            else if (strcmp(entry->name, "mnt/disk") == 0) kind = "diskfs";
        }
        vga_draw_string_small(x + 199, row_y + 1, kind, text_color);
    }
    if (file_manager_entry_count > DESKTOP_FM_VISIBLE_ROWS) {
        char scroll_info[24];
        unsigned int first = file_manager_scroll + 1;
        unsigned int last = file_manager_scroll + DESKTOP_FM_VISIBLE_ROWS;
        if (last > file_manager_entry_count) last = file_manager_entry_count;
        scroll_info[0] = '(';
        unsigned int out = 1;
        out += file_manager_append_number(scroll_info + out, first);
        scroll_info[out++] = '-';
        out += file_manager_append_number(scroll_info + out, last);
        scroll_info[out++] = '/';
        out += file_manager_append_number(scroll_info + out, file_manager_entry_count);
        scroll_info[out++] = ')';
        scroll_info[out] = '\0';
        vga_draw_string_small(x + 222, y + 147, scroll_info, 8);
    }
    vga_draw_string_small(x + 9, y + 147, file_manager_status, 8);
}

static void draw_window_content(int type, const DesktopWindow *window) {
    int x = window->x;
    int y = window->y;

    if (type == DESKTOP_PROGRAM_MANAGER) {
        vga_fill_rect(x + 8, y + 23, window->width - 16, window->height - 31, 7);
        vga_fill_rect(x + 10, y + 25, window->width - 20, 1, 8);
        vga_draw_string_small(x + 16, y + 26, "Main", 0);
        draw_button(x + 17, y + 43, 102, 32, "File Manager");
        draw_button(x + 136, y + 43, 102, 32, "Shell");
        draw_button(x + 17, y + 82, 102, 32, "Notepad");
        draw_button(x + 136, y + 82, 102, 32, "Control");
        vga_draw_string_small(x + 17, y + 121, "ESC/Q exit  TAB next  M min", 8);
    } else if (type == DESKTOP_FILE_MANAGER) {
        file_manager_draw(window);
    } else if (type == DESKTOP_NOTEPAD) {
        vga_fill_rect(x + 9, y + 22, window->width - 18, window->height - 31, 15);
        unsigned int line_count = 0;
        for (unsigned int i = 0; i < notepad_length; i++) {
            if (notepad_text[i] == '\n') line_count++;
        }
        if (notepad_length) line_count++;
        unsigned int first_line = line_count > 9 ? line_count - 9 : 0;
        unsigned int line = 0;
        unsigned int row = 0;
        char text_line[30];
        unsigned int col = 0;
        for (unsigned int i = 0; i <= notepad_length && row < 9; i++) {
            char character = i < notepad_length ? notepad_text[i] : '\n';
            if (character == '\n' || col == sizeof(text_line) - 1) {
                if (line >= first_line) {
                    text_line[col] = '\0';
                    vga_draw_string_small(x + 14, y + 27 + (int)row * 10, text_line, 0);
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
        vga_draw_string_small(x + 14, y + 124, notepad_status, 1);
    } else if (type == DESKTOP_CONTROL_PANEL) {
        char display_info[40];
        format_display_info(display_info, sizeof(display_info));
        vga_draw_string_small(x + 14, y + 27, "Display", 1);
        vga_draw_string_small(x + 22, y + 44, display_info, 0);
        vga_draw_string_small(x + 14, y + 62, "Theme", 1);
        draw_button(x + 20, y + 77, 100, 17, desktop_theme ? "Green" : "Classic blue");
        vga_draw_string_small(x + 130, y + 62, "Resolution", 1);
        draw_button(x + 130, y + 77, 102, 17, "Reboot");
        vga_draw_string_small(x + 14, y + 100, "Keyboard", 1);
        draw_button(x + 100, y + 96, 70, 17, keyboard_get_layout());
        vga_draw_string_small(x + 14, y + 119, "Wallpaper:", 8);
        vga_draw_string_small(x + 94, y + 119, wallpaper_message, 8);
        vga_draw_string_small(x + 14, y + 130, "Type resolution at boot", 8);
    } else if (type == DESKTOP_ABOUT) {
        vga_draw_string_small(x + 16, y + 34, "1024OS", 1);
        vga_draw_string_small(x + 16, y + 54, "CPU-rendered desktop", 0);
        vga_draw_string_small(x + 16, y + 74, "PNG wallpaper from shell", 0);
        vga_draw_string_small(x + 16, y + 104, "No full-screen buffer.", 8);
    } else if (type == DESKTOP_SHELL) {
        vga_fill_rect(x + 7, y + 21, window->width - 14, window->height - 29, 0);
        vga_fill_rect(x + 8, y + 22, window->width - 16, 11, 1);
        vga_draw_string_small(x + 11, y + 24, "1024OS COMMAND SHELL  |  /", 15);
        shell_draw_output(window);
        vga_fill_rect(x + 8, y + 141, window->width - 16, 1, 8);
        vga_fill_rect(x + 8, y + 143, window->width - 16, 14, 0);
        vga_draw_string_small(x + 11, y + 146, "$", 14);
        unsigned int input_start = shell_input_length > 30 ? shell_input_length - 30 : 0;
        vga_draw_string_small(x + 23, y + 146, shell_input + input_start, 15);
        vga_fill_rect(x + 23 + (int)(shell_input_length - input_start) * 8, y + 155, 5, 1, 15);
    }
}

static void draw_window(int type) {
    DesktopWindow *window = &windows[type];
    int x = window->x;
    int y = window->y;
    int width = window->width;
    int height = window->height;
    unsigned char title_color = type == active_window ? 1 : 8;

    vga_fill_rect(x + 4, y + 4, width, height, 0);
    vga_fill_rect(x, y, width, height, 7);
    vga_fill_rect(x, y, width, 1, 15);
    vga_fill_rect(x, y, 1, height, 15);
    vga_fill_rect(x, y + height - 1, width, 1, 0);
    vga_fill_rect(x + width - 1, y, 1, height, 0);
    vga_fill_rect(x + 2, y + 2, width - 4, 16, title_color);
    if (type == active_window) {
        vga_fill_rect(x + 2, y + 2, width - 4, 2, 9);
    }
    vga_draw_string_small(x + 6, y + 5, window_titles[type], 15);
    draw_button(x + width - 31, y + 4, 12, 12, "_");
    draw_button(x + width - 16, y + 4, 12, 12, "x");
    draw_window_content(type, window);
}

static void draw_desktop_icon(int y, int type, const char *label) {
    vga_fill_rect(10, y + 2, 21, 17, 8);
    vga_fill_rect(9, y + 1, 21, 16, 15);
    vga_fill_rect(11, y + 3, 17, 12, type == DESKTOP_FILE_MANAGER ? 14 : 1);
    if (type == DESKTOP_NOTEPAD) {
        vga_fill_rect(14, y + 5, 10, 1, 15);
        vga_fill_rect(14, y + 8, 10, 1, 15);
        vga_fill_rect(14, y + 11, 7, 1, 15);
    } else if (type == DESKTOP_SHELL) {
        vga_draw_string_small(13, y + 5, ">_", 15);
    } else if (type == DESKTOP_CONTROL_PANEL) {
        vga_fill_rect(16, y + 5, 7, 7, 14);
        vga_fill_rect(18, y + 4, 3, 9, 8);
        vga_fill_rect(15, y + 7, 9, 3, 8);
    }
    vga_draw_string_small(4, y + 20, label, 15);
}

static void draw_start_menu(void) {
    vga_fill_rect(2, 79, 100, 100, 0);
    vga_fill_rect(3, 80, 96, 96, 7);
    vga_fill_rect(3, 80, 15, 96, 1);
    vga_draw_string_small(5, 87, "OS", 15);
    vga_fill_rect(21, 84, 74, 1, 8);
    vga_draw_string_small(25, 87, "Programs", 0);
    vga_draw_string_small(25, 99, "Files", 0);
    vga_draw_string_small(25, 111, "Notepad", 0);
    vga_draw_string_small(25, 123, "Control", 0);
    vga_draw_string_small(25, 135, "About", 0);
    vga_draw_string_small(25, 147, "Shell", 0);
    vga_draw_string_small(25, 159, "Exit", 0);
}

static void draw_taskbar(void) {
    vga_fill_rect(0, DESKTOP_TASKBAR_Y, VGA_WIDTH, VGA_HEIGHT - DESKTOP_TASKBAR_Y, 7);
    vga_fill_rect(0, DESKTOP_TASKBAR_Y, VGA_WIDTH, 1, 15);
    draw_button(2, 182, 38, 15, "Menu");

    int button_x = 42;
    for (int i = 0; i < window_count; i++) {
        int type = z_order[i];
        if (!windows[type].open) continue;
        draw_button(button_x, 182, 36, 15, taskbar_titles[type]);
        if (type == active_window && !windows[type].minimized) {
            vga_fill_rect(button_x + 2, 195, 32, 1, 1);
        }
        button_x += 38;
    }
    vga_fill_rect(275, 182, 42, 15, 8);
    vga_fill_rect(275, 182, 42, 1, 15);
    vga_draw_string_small(282, 186, "1024", 0);
}

static void draw_desktop_wallpaper(void) {
    if (wallpaper_pixels) {
        desktop_gfx_blit_rgb(wallpaper_pixels, 320, 180);
        return;
    }
    vga_fill_rect(0, 0, VGA_WIDTH, DESKTOP_TASKBAR_Y, 3);
    vga_fill_rect(0, 0, VGA_WIDTH, 62, 1);
    vga_fill_rect(0, 62, VGA_WIDTH, 34, 3);
    vga_fill_rect(209, 20, 48, 7, 15);
    vga_fill_rect(218, 16, 29, 5, 15);
    vga_fill_rect(46, 49, 55, 7, 15);
    vga_fill_rect(57, 45, 32, 5, 15);
    for (int y = 86; y < DESKTOP_TASKBAR_Y; y++) {
        int left_edge = 104 + (y < 132 ? (132 - y) / 3 : (y - 132) / 4);
        int right_edge = 199 - (y < 119 ? (119 - y) / 3 : (y - 119) / 5);
        vga_fill_rect(0, y, left_edge, 1, 2);
        vga_fill_rect(right_edge, y, VGA_WIDTH - right_edge, 1, 10);
    }
    vga_fill_rect(0, 158, 320, 22, 2);
}

static void draw_pointer_at(int x, int y) {
    for (int row = 0; row < 9; row++) {
        for (int col = 0; col <= row / 2; col++) {
            vga_xor_pixel(x + col, y + row, 0x0F);
        }
    }
}

static void desktop_draw(void) {
    draw_desktop_wallpaper();
    draw_desktop_icon(5, DESKTOP_FILE_MANAGER, "Files");
    draw_desktop_icon(39, DESKTOP_NOTEPAD, "Notes");
    draw_desktop_icon(73, DESKTOP_CONTROL_PANEL, "Setup");
    draw_desktop_icon(107, DESKTOP_ABOUT, "About");
    draw_desktop_icon(141, DESKTOP_SHELL, "Shell");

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
            point_in_rect(x, y, window->x, window->y, window->width, window->height)) {
            return type;
        }
    }
    return -1;
}

static void desktop_click(int x, int y, int *running) {
    if (y >= DESKTOP_TASKBAR_Y) {
        if (x < 40) {
            start_menu_open = !start_menu_open;
            return;
        }
        int button = (x - 42) / 38;
        if (x >= 42 && x < 270 && (x - 42) % 38 < 36 && button < window_count) {
            int type = z_order[button];
            if (windows[type].minimized || type != active_window) {
                window_open(type);
            } else {
                window_minimize(type);
            }
        }
        return;
    }

    if (start_menu_open && point_in_rect(x, y, 21, 84, 75, 84)) {
        int item = (y - 84) / 12;
        if (item == 0)
            window_open(DESKTOP_PROGRAM_MANAGER);
        else if (item == 1)
            window_open(DESKTOP_FILE_MANAGER);
        else if (item == 2)
            window_open(DESKTOP_NOTEPAD);
        else if (item == 3)
            window_open(DESKTOP_CONTROL_PANEL);
        else if (item == 4)
            window_open(DESKTOP_ABOUT);
        else if (item == 5)
            window_open(DESKTOP_SHELL);
        else if (item == 6) {
            start_menu_open = 0;
            *running = 0;
        } else
            start_menu_open = 0;
        return;
    }

    int type = window_at(x, y);
    if (type >= 0) {
        DesktopWindow *window = &windows[type];
        window_raise(type);
        if (point_in_rect(x, y, window->x + window->width - 16, window->y + 4, 12, 12)) {
            window_close(type);
            dragging_window = -1;
            return;
        }
        if (point_in_rect(x, y, window->x + window->width - 31, window->y + 4, 12, 12)) {
            window_minimize(type);
            dragging_window = -1;
            return;
        }
        if (y < window->y + 20) {
            dragging_window = type;
            return;
        }
        dragging_window = -1;
        if (type == DESKTOP_FILE_MANAGER) {
            int relative_x = x - window->x;
            int relative_y = y - window->y;
            if (file_manager_preview_active) {
                if (point_in_rect(relative_x, relative_y, 8, 31, 40, 14)) {
                    file_manager_back();
                } else if (point_in_rect(relative_x, relative_y, 53, 31, 56, 14)) {
                    file_manager_set_wallpaper();
                }
            } else if (point_in_rect(relative_x, relative_y, 8, 31, 40, 14)) {
                file_manager_back();
            } else if (point_in_rect(relative_x, relative_y, 53, 31, 48, 14)) {
                file_manager_parent();
            } else if (relative_y >= 61 &&
                       relative_y < 61 + DESKTOP_FM_VISIBLE_ROWS * 9) {
                unsigned int row = (unsigned int)(relative_y - 61) / 9;
                unsigned int index = file_manager_scroll + row;
                if (index < file_manager_entry_count) {
                    if (file_manager_mouse_selection == (int)index) {
                        file_manager_open_selection();
                    } else {
                        file_manager_selection = index;
                        file_manager_mouse_selection = (int)index;
                    }
                }
            }
        } else if (type == DESKTOP_PROGRAM_MANAGER) {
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
                keyboard_set_layout(strcmp(keyboard_get_layout(), "us") == 0 ? "es" : "us");
            } else if (point_in_rect(relative_x, relative_y, 130, 77, 102, 17)) {
                sys_reboot();
            }
        }
        return;
    }

    if (point_in_rect(x, y, 4, 5, 34, 29)) {
        window_open(DESKTOP_FILE_MANAGER);
    } else if (point_in_rect(x, y, 4, 39, 34, 29)) {
        window_open(DESKTOP_NOTEPAD);
    } else if (point_in_rect(x, y, 4, 73, 34, 29)) {
        window_open(DESKTOP_CONTROL_PANEL);
    } else if (point_in_rect(x, y, 4, 107, 34, 29)) {
        window_open(DESKTOP_ABOUT);
    } else if (point_in_rect(x, y, 4, 141, 34, 29)) {
        window_open(DESKTOP_SHELL);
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

static void desktop_shell_history_reset_navigation(void) {
    shell_history_position = shell_history_count;
    shell_history_has_draft = 0;
}

static void desktop_shell_history_replace(const char *command) {
    unsigned int length = 0;
    while (command[length] && length + 1 < sizeof(shell_input)) {
        shell_input[length] = command[length];
        length++;
    }
    shell_input[length] = '\0';
    shell_input_length = length;
}

static void desktop_shell_history_record(const char *command) {
    if (!command[0]) {
        desktop_shell_history_reset_navigation();
        return;
    }
    if (shell_history_count &&
        strcmp(shell_history[shell_history_count - 1], command) == 0) {
        desktop_shell_history_reset_navigation();
        return;
    }
    if (shell_history_count == DESKTOP_SHELL_HISTORY_SIZE) {
        for (unsigned int i = 1; i < DESKTOP_SHELL_HISTORY_SIZE; i++) {
            strcpy(shell_history[i - 1], shell_history[i]);
        }
        shell_history_count--;
    }
    strcpy(shell_history[shell_history_count++], command);
    desktop_shell_history_reset_navigation();
}

static void desktop_shell_history_previous(void) {
    if (!shell_history_count) return;
    if (shell_history_position == shell_history_count) {
        strcpy(shell_history_draft, shell_input);
        shell_history_has_draft = 1;
    }
    if (shell_history_position > 0) shell_history_position--;
    desktop_shell_history_replace(shell_history[shell_history_position]);
}

static void desktop_shell_history_next(void) {
    if (shell_history_position >= shell_history_count) return;
    shell_history_position++;
    if (shell_history_position == shell_history_count) {
        desktop_shell_history_replace(shell_history_has_draft ? shell_history_draft : "");
        shell_history_has_draft = 0;
    } else {
        desktop_shell_history_replace(shell_history[shell_history_position]);
    }
}

static void desktop_execute_shell_line(void) {
    if (!shell_input_length) return;
    shell_input[shell_input_length] = '\0';
    desktop_shell_history_record(shell_input);
    desktop_append_shell_output("> ");
    desktop_append_shell_output(shell_input);
    desktop_append_shell_output("\n");
    if (strcmp(shell_input, "wallpaper") == 0) {
        desktop_append_shell_output("Usage: wallpaper /path/image.png (or wallpaper off)\n");
    } else if (strncmp(shell_input, "wallpaper ", 10) == 0) {
        if (desktop_set_wallpaper(shell_input + 10) == 0) {
            desktop_append_shell_output("Wallpaper updated.\n");
        } else {
            desktop_append_shell_output("PNG load failed; wallpaper unchanged.\n");
        }
    } else {
        unsigned int captured = 0;
        print_set_capture(shell_capture, sizeof(shell_capture), &captured);
        char command[DESKTOP_SHELL_INPUT];
        for (unsigned int i = 0; i <= shell_input_length; i++) {
            command[i] = shell_input[i];
        }
        (void)parse_and_execute_single(command);
        print_set_capture(0, 0, 0);
        desktop_append_shell_output(shell_capture);
        if (captured && shell_capture[captured - 1] != '\n') desktop_append_shell_output("\n");
    }
    shell_input_length = 0;
    shell_input[0] = '\0';
}

static int desktop_handle_key(unsigned char scancode, int extended, int *running) {
    int redraw = 0;
    if (scancode == 0x2A || scancode == 0x36) {
        shift_pressed = 1;
    } else if (scancode == 0xAA || scancode == 0xB6) {
        shift_pressed = 0;
    } else if (scancode == 0x01) {
        *running = 0;
    } else if (scancode == 0x0F) {
        int previous_active = active_window;
        desktop_cycle_window();
        redraw = active_window != previous_active;
    } else if (scancode == 0x32 && active_window >= 0 && active_window != DESKTOP_NOTEPAD &&
               active_window != DESKTOP_SHELL) {
        window_minimize(active_window);
        redraw = 1;
    } else if (scancode == 0x1C) {
        if (active_window == DESKTOP_SHELL) {
            desktop_execute_shell_line();
            redraw = 1;
        } else if (active_window == DESKTOP_FILE_MANAGER) {
            if (file_manager_preview_active) {
                file_manager_back();
            } else {
                file_manager_open_selection();
            }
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
            desktop_click(pointer_x, pointer_y, running);
            redraw = 1;
        }
    } else if (!extended && active_window == DESKTOP_FILE_MANAGER && scancode == 0x0E) {
        if (file_manager_preview_active) {
            file_manager_back();
        } else {
            file_manager_parent();
        }
        redraw = 1;
    } else if (active_window == DESKTOP_FILE_MANAGER && scancode == 0x48) {
        if (file_manager_preview_active) file_manager_back();
        else file_manager_select(-1);
        redraw = 1;
    } else if (active_window == DESKTOP_FILE_MANAGER && scancode == 0x50) {
        if (file_manager_preview_active) file_manager_back();
        else file_manager_select(1);
        redraw = 1;
    } else if (active_window == DESKTOP_FILE_MANAGER && scancode == 0x49) {
        if (!file_manager_preview_active) file_manager_select(-(int)DESKTOP_FM_VISIBLE_ROWS);
        redraw = 1;
    } else if (active_window == DESKTOP_FILE_MANAGER && scancode == 0x51) {
        if (!file_manager_preview_active) file_manager_select(DESKTOP_FM_VISIBLE_ROWS);
        redraw = 1;
    } else if (active_window == DESKTOP_FILE_MANAGER && scancode == 0x4B) {
        file_manager_back();
        redraw = 1;
    } else if (active_window == DESKTOP_FILE_MANAGER && scancode == 0x4D) {
        if (file_manager_preview_active) file_manager_back();
        else file_manager_open_selection();
        redraw = 1;
    } else if (!extended && active_window == DESKTOP_FILE_MANAGER) {
        char character = get_ascii(scancode, shift_pressed);
        if (character == 'w' || character == 'W') {
            file_manager_set_wallpaper();
            redraw = 1;
        }
    } else if (!extended && active_window == DESKTOP_NOTEPAD && scancode == 0x3C) {
        if (ramfs_write("notes.txt", notepad_text) == 0) {
            notepad_status[0] = '\0';
        } else {
            notepad_status[0] = 'S';
            notepad_status[1] = 'a';
            notepad_status[2] = 'v';
            notepad_status[3] = 'e';
            notepad_status[4] = ' ';
            notepad_status[5] = 'e';
            notepad_status[6] = 'r';
            notepad_status[7] = 'r';
            notepad_status[8] = 'o';
            notepad_status[9] = 'r';
            notepad_status[10] = '\0';
        }
        redraw = 1;
    } else if (!extended && active_window == DESKTOP_NOTEPAD && scancode == 0x0E) {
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
    } else if (!extended && active_window == DESKTOP_NOTEPAD && scancode == 0x1C) {
        if (notepad_length + 1 < sizeof(notepad_text)) {
            notepad_text[notepad_length++] = '\n';
            notepad_text[notepad_length] = '\0';
        }
        redraw = 1;
    } else if (!extended && active_window == DESKTOP_SHELL && scancode == 0x0E) {
        if (shell_input_length) {
            desktop_shell_history_reset_navigation();
            shell_input[--shell_input_length] = '\0';
        }
        redraw = 1;
    } else if (active_window == DESKTOP_SHELL && scancode == 0x48) {
        desktop_shell_history_previous();
        redraw = 1;
    } else if (active_window == DESKTOP_SHELL && scancode == 0x50) {
        desktop_shell_history_next();
        redraw = 1;
    } else if (scancode == 0x48) {
        pointer_y -= 5;
    } else if (scancode == 0x50) {
        pointer_y += 5;
    } else if (scancode == 0x4B) {
        pointer_x -= 5;
    } else if (scancode == 0x4D) {
        pointer_x += 5;
    } else if (active_window == DESKTOP_NOTEPAD && notepad_length + 1 < sizeof(notepad_text)) {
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
    } else if (active_window == DESKTOP_SHELL && shell_input_length + 1 < sizeof(shell_input)) {
        char character = get_ascii(scancode, shift_pressed);
        if (character >= 32 && character <= 126) {
            desktop_shell_history_reset_navigation();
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

int _start(void) {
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
    desktop_append_shell_output("1024OS shell. Try wallpaper /media/cdrom/IMAGE.PNG.\n");

    if (!fb_is_active()) vga_enter_mode13h();
    desktop_gfx_init();
    desktop_apply_theme();
    int running = 1;
    int extended_scancode = 0;
    int drawn_pointer_x = pointer_x;
    int drawn_pointer_y = pointer_y;
    desktop_draw();
    desktop_gfx_present();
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
            desktop_click(pointer_x, pointer_y, &running);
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
            desktop_gfx_present();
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

    desktop_restore_palette();
    if (wallpaper_pixels) {
        kfree(wallpaper_pixels);
        wallpaper_pixels = 0;
    }
    if (fb_is_active())
        clear_screen();
    else
        vga_exit_to_text();
    return 0;
}
