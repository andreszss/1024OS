#include <sys/nano.h>
#include <sys/functions.h>
#include <sys/keyboard.h>
#include <sys/ramfs.h>
#include <sys/screen.h>
#include <sys/sysrecurses.h>
#include <sys/vfs.h>

#define NANO_BUFFER_SIZE 1024
#define NANO_SCREEN_ROWS 21
#define NANO_LINE_WIDTH 76

static char nano_buffer[NANO_BUFFER_SIZE];
static char nano_path[RAMFS_NAME_LEN];
static unsigned int nano_length;
static unsigned int nano_cursor;
static unsigned int nano_view_top;
static int nano_dirty;
static int nano_saved;

static void nano_visual_position(unsigned int position, unsigned int *line,
                                 unsigned int *column) {
    unsigned int visual_line = 0;
    unsigned int visual_column = 0;
    for (unsigned int i = 0; i < position; i++) {
        if (nano_buffer[i] == '\n') {
            visual_line++;
            visual_column = 0;
        } else if (++visual_column == NANO_LINE_WIDTH) {
            visual_line++;
            visual_column = 0;
        }
    }
    *line = visual_line;
    *column = visual_column;
}

static unsigned int nano_line_start(unsigned int visual_line) {
    unsigned int line = 0;
    unsigned int column = 0;
    for (unsigned int i = 0; i < nano_length; i++) {
        if (line == visual_line) return i;
        if (nano_buffer[i] == '\n') {
            line++;
            column = 0;
        } else if (++column == NANO_LINE_WIDTH) {
            line++;
            column = 0;
        }
    }
    return nano_length;
}

static void nano_render(void) {
    unsigned int cursor_line;
    unsigned int cursor_column;
    nano_visual_position(nano_cursor, &cursor_line, &cursor_column);
    if (cursor_line < nano_view_top) nano_view_top = cursor_line;
    if (cursor_line >= nano_view_top + NANO_SCREEN_ROWS) {
        nano_view_top = cursor_line - NANO_SCREEN_ROWS + 1;
    }

    clear_screen();
    print(" GNU nano 1024OS  |  ", 0x1F);
    print(nano_path, 0x1F);
    print(nano_dirty ? "  [Modified]\n" : "\n", nano_dirty ? 0x4F : 0x1F);

    unsigned int line = nano_view_top;
    unsigned int column = 0;
    unsigned int index = nano_line_start(nano_view_top);
    term_y = 2;
    term_x = 0;
    while (line < nano_view_top + NANO_SCREEN_ROWS) {
        if (index >= nano_length) break;
        char character = nano_buffer[index++];
        if (character == '\n') {
            put_char('\n', 0x07);
            line++;
            column = 0;
        } else {
            put_char(character, 0x07);
            if (++column == NANO_LINE_WIDTH) {
                put_char('\n', 0x07);
                line++;
                column = 0;
            }
        }
    }

    term_y = 23;
    term_x = 0;
    print("^O Save       ^X Exit       Arrows Move", 0x70);
    term_y = 24;
    term_x = 0;
    print("Backspace/Delete edit | RAMFS files only", 0x70);

    if (cursor_line >= nano_view_top &&
        cursor_line < nano_view_top + NANO_SCREEN_ROWS) {
        term_y = (int)(2 + cursor_line - nano_view_top);
        term_x = (int)(cursor_column + 1);
        update_cursor();
    }
}

static int nano_save(void) {
    if (ramfs_write(nano_path, nano_buffer) != 0) return -1;
    nano_dirty = 0;
    nano_saved = 1;
    return 0;
}

static int nano_wait_key(void) {
    unsigned char scancode;
    while (1) {
        if (keyboard_queue_pop(&scancode) && !(scancode & 0x80) &&
            scancode != 0xE0) return scancode;
        asm volatile("hlt");
    }
}

static void nano_insert(char character) {
    if (nano_length + 1 >= sizeof(nano_buffer)) return;
    for (unsigned int i = nano_length; i > nano_cursor; i--) {
        nano_buffer[i] = nano_buffer[i - 1];
    }
    nano_buffer[nano_cursor++] = character;
    nano_length++;
    nano_buffer[nano_length] = '\0';
    nano_dirty = 1;
}

static void nano_delete_before_cursor(void) {
    if (!nano_cursor) return;
    for (unsigned int i = nano_cursor - 1; i < nano_length; i++) {
        nano_buffer[i] = nano_buffer[i + 1];
    }
    nano_cursor--;
    nano_length--;
    nano_dirty = 1;
}

static void nano_delete_at_cursor(void) {
    if (nano_cursor >= nano_length) return;
    for (unsigned int i = nano_cursor; i < nano_length; i++) {
        nano_buffer[i] = nano_buffer[i + 1];
    }
    nano_length--;
    nano_dirty = 1;
}

static void nano_move_vertical(int direction) {
    unsigned int line;
    unsigned int column;
    nano_visual_position(nano_cursor, &line, &column);
    if (direction < 0 && !line) return;
    unsigned int target_line = direction < 0 ? line - 1 : line + 1;
    unsigned int target = nano_line_start(target_line);
    unsigned int target_end = target;
    while (target_end < nano_length && nano_buffer[target_end] != '\n' &&
           target_end - target < NANO_LINE_WIDTH) {
        target_end++;
    }
    nano_cursor = target + column;
    if (nano_cursor > target_end) nano_cursor = target_end;
}

int nano_run(const char *filename) {
    if (!filename || !*filename) {
        print("Uso: nano <archivo-en-/ram>\n", 0x0E);
        return 1;
    }
    for (unsigned int i = 0; filename[i]; i++) {
        if (filename[i] == ' ' || filename[i] == '\t') {
            print("nano: usa una ruta sin espacios.\n", 0x0C);
            return 1;
        }
    }
    if (vfs_resolve_ramfs_path(filename, nano_path, sizeof(nano_path)) != 0 ||
        !*nano_path) {
        print("nano: solo se pueden editar archivos de /ram.\n", 0x0C);
        return 1;
    }

    int created = ramfs_touch(nano_path) == 0;
    unsigned int loaded_size = 0;
    if (ramfs_read_file(nano_path, nano_buffer, sizeof(nano_buffer),
                        &loaded_size) != 0) {
        if (created) ramfs_rm(nano_path);
        print("nano: archivo no disponible o supera 1023 bytes.\n", 0x0C);
        return 1;
    }

    nano_length = loaded_size;
    nano_cursor = nano_length;
    nano_view_top = 0;
    nano_dirty = 0;
    nano_saved = 0;
    int running = 1;
    int extended = 0;
    int shift = 0;
    int ctrl = 0;

    while (running) {
        nano_render();
        unsigned char scancode;
        while (keyboard_queue_pop(&scancode)) {
            if (scancode == 0xE0) {
                extended = 1;
                continue;
            }
            if (scancode == 0x2A || scancode == 0x36) {
                shift = 1;
                continue;
            }
            if (scancode == 0xAA || scancode == 0xB6) {
                shift = 0;
                continue;
            }
            if (scancode == 0x1D) {
                ctrl = 1;
                continue;
            }
            if (scancode == 0x9D) {
                ctrl = 0;
                continue;
            }
            if (scancode & 0x80) {
                extended = 0;
                continue;
            }

            if (ctrl && scancode == 0x18) {
                if (nano_save() != 0) {
                    term_y = 22;
                    term_x = 0;
                    print("Error saving file (RAMFS full?)", 0x4F);
                    asm volatile("hlt");
                }
            } else if (ctrl && scancode == 0x2D) {
                if (!nano_dirty) {
                    running = 0;
                } else {
                    term_y = 22;
                    term_x = 0;
                    print("Save modified buffer? (y/n/c)", 0x4F);
                    int answer = nano_wait_key();
                    if (answer == 0x15) {
                        if (nano_save() == 0) running = 0;
                    } else if (answer == 0x31) {
                        running = 0;
                    }
                }
            } else if (extended && scancode == 0x4B) {
                if (nano_cursor) nano_cursor--;
            } else if (extended && scancode == 0x4D) {
                if (nano_cursor < nano_length) nano_cursor++;
            } else if (extended && scancode == 0x48) {
                nano_move_vertical(-1);
            } else if (extended && scancode == 0x50) {
                nano_move_vertical(1);
            } else if (extended && scancode == 0x47) {
                while (nano_cursor && nano_buffer[nano_cursor - 1] != '\n') {
                    nano_cursor--;
                }
            } else if (extended && scancode == 0x4F) {
                while (nano_cursor < nano_length &&
                       nano_buffer[nano_cursor] != '\n') nano_cursor++;
            } else if (extended && scancode == 0x53) {
                nano_delete_at_cursor();
            } else if (!extended && scancode == 0x0E) {
                nano_delete_before_cursor();
            } else if (!extended && scancode == 0x1C) {
                nano_insert('\n');
            } else if (!extended && !ctrl) {
                char character = get_ascii(scancode, shift);
                if (character >= 32 && character <= 126) nano_insert(character);
            }
            extended = 0;
        }
        asm volatile("sti; hlt" ::: "memory");
    }

    if (created && !nano_saved) {
        ramfs_rm(nano_path);
    }
    clear_screen();
    return 0;
}
