#include <arch/sysrecurses.h>
#include <drivers/fb.h>
#include <drivers/screen.h>
#include <fs/vfs.h>
#include <lib/functions.h>
#include <shell/commands.h>
#include <shell/line_editor.h>

static char command_history[COMMAND_HISTORY_SIZE][80];
static char command_history_draft[80];
static unsigned int command_history_count;
static unsigned int command_history_position;
static int command_history_has_draft;
static int line_cursor = 0;

static void move_screen_cursor_back(int steps) {
    for (int i = 0; i < steps; i++) {
        if (term_x == 0) {
            if (term_y > 0) {
                term_y--;
                term_x = 79;
            }
        } else {
            term_x--;
        }
    }
    update_cursor();
}

static void move_screen_cursor_forward(int steps) {
    for (int i = 0; i < steps; i++) {
        if (term_x >= 79) {
            term_x = 0;
            term_y++;
            scroll();
        } else {
            term_x++;
        }
    }
    update_cursor();
}

static void redraw_from_cursor(int clear_extra) {
    int saved_x = term_x;
    int saved_y = term_y;

    for (int i = line_cursor; i < buffer_idx; i++) {
        put_char(command_buffer[i], 0x0F);
    }
    for (int i = 0; i < clear_extra; i++) {
        put_char(' ', 0x07);
    }

    term_x = saved_x;
    term_y = saved_y;
    update_cursor();
}

static void clear_current_command_line(void) {
    if (line_cursor < buffer_idx) {
        move_screen_cursor_forward(buffer_idx - line_cursor);
    }
    while (buffer_idx > 0) {
        buffer_idx--;
        move_screen_cursor_back(1);
        if (fb_is_active()) {
            fb_put_cell(term_x, term_y, ' ', 0x07);
        } else {
            unsigned int cell = (unsigned int)(term_y * 80 + term_x) * 2;
            video_memory[cell] = ' ';
            video_memory[cell + 1] = 0x07;
        }
    }
    line_cursor = 0;
    command_buffer[0] = '\0';
    update_cursor();
}

static void replace_current_command(const char *command) {
    clear_current_command_line();

    unsigned int length = 0;
    while (command[length] && length < sizeof(command_buffer) - 1) {
        command_buffer[length] = command[length];
        put_char(command[length], 0x0F);
        length++;
    }
    command_buffer[length] = '\0';
    buffer_idx = (int)length;
    line_cursor = (int)length;
}

void line_editor_reset(void) {
    line_cursor = 0;
}

void line_editor_insert_char(char character) {
    if (!character || buffer_idx >= (int)sizeof(command_buffer) - 1) return;

    command_history_cancel_navigation();
    for (int i = buffer_idx; i > line_cursor; i--) {
        command_buffer[i] = command_buffer[i - 1];
    }
    command_buffer[line_cursor] = character;
    buffer_idx++;
    command_buffer[buffer_idx] = '\0';

    put_char(character, 0x0F);
    line_cursor++;
    redraw_from_cursor(0);
}

void line_editor_backspace(void) {
    if (line_cursor <= 0) return;

    command_history_cancel_navigation();
    for (int i = line_cursor - 1; i < buffer_idx - 1; i++) {
        command_buffer[i] = command_buffer[i + 1];
    }
    buffer_idx--;
    line_cursor--;
    command_buffer[buffer_idx] = '\0';

    move_screen_cursor_back(1);
    redraw_from_cursor(1);
}

void line_editor_delete(void) {
    if (line_cursor >= buffer_idx) return;

    command_history_cancel_navigation();
    for (int i = line_cursor; i < buffer_idx - 1; i++) {
        command_buffer[i] = command_buffer[i + 1];
    }
    buffer_idx--;
    command_buffer[buffer_idx] = '\0';

    redraw_from_cursor(1);
}

void line_editor_move_left(void) {
    if (line_cursor <= 0) return;
    line_cursor--;
    move_screen_cursor_back(1);
}

void line_editor_move_right(void) {
    if (line_cursor >= buffer_idx) return;
    line_cursor++;
    move_screen_cursor_forward(1);
}

void line_editor_move_home(void) {
    if (line_cursor <= 0) return;
    move_screen_cursor_back(line_cursor);
    line_cursor = 0;
}

void line_editor_move_end(void) {
    if (line_cursor >= buffer_idx) return;
    move_screen_cursor_forward(buffer_idx - line_cursor);
    line_cursor = buffer_idx;
}

void line_editor_clear_screen(void) {
    clear_screen();
    print_prompt();
    for (int i = 0; i < buffer_idx; i++) {
        put_char(command_buffer[i], 0x0F);
    }
    if (line_cursor < buffer_idx) {
        move_screen_cursor_back(buffer_idx - line_cursor);
    }
}

typedef struct {
    const char *prefix;
    int prefix_len;
    char common[80];
    int common_len;
    int matches;
    int is_dir;
} AutocompleteContext;

static int str_starts_with(const char *str, const char *prefix, int len) {
    for (int i = 0; i < len; i++) {
        if (str[i] == '\0' || str[i] != prefix[i]) return 0;
    }
    return 1;
}

static void autocomplete_consider(AutocompleteContext *ctx, const char *candidate, int is_dir) {
    if (!str_starts_with(candidate, ctx->prefix, ctx->prefix_len)) return;

    if (ctx->matches == 0) {
        int len = 0;
        while (candidate[len] && len < (int)sizeof(ctx->common) - 1) {
            ctx->common[len] = candidate[len];
            len++;
        }
        ctx->common[len] = '\0';
        ctx->common_len = len;
        ctx->is_dir = is_dir;
    } else {
        int i = ctx->prefix_len;
        while (i < ctx->common_len && candidate[i] && ctx->common[i] == candidate[i]) {
            i++;
        }
        ctx->common[i] = '\0';
        ctx->common_len = i;
        ctx->is_dir = 0;
    }
    ctx->matches++;
}

static void vfs_autocomplete_visitor(const char *name, int is_dir, void *context) {
    AutocompleteContext *ctx = (AutocompleteContext *)context;
    autocomplete_consider(ctx, name, is_dir);
}

void line_editor_autocomplete(void) {
    static const char *const commands[] = {
        "beep", "cat",    "cd",       "clear",    "date",   "dmesg", "echo",  "env",
        "nano", "halt",   "heaptest", "help",     "log",    "ls",    "mem",   "memtest",
        "pwd",  "reboot", "setdate",  "shutdown", "tetris", "uname", "uptime"};

    int word_start = line_cursor;
    while (word_start > 0 && command_buffer[word_start - 1] != ' ') {
        word_start--;
    }

    int has_space_before = 0;
    for (int i = 0; i < word_start; i++) {
        if (command_buffer[i] == ' ') {
            has_space_before = 1;
            break;
        }
    }

    int word_len = line_cursor - word_start;
    char prefix[80];
    if (word_len >= (int)sizeof(prefix)) return;
    for (int i = 0; i < word_len; i++) {
        prefix[i] = command_buffer[word_start + i];
    }
    prefix[word_len] = '\0';

    AutocompleteContext ctx;
    ctx.prefix = prefix;
    ctx.prefix_len = word_len;
    ctx.common[0] = '\0';
    ctx.common_len = 0;
    ctx.matches = 0;
    ctx.is_dir = 0;

    if (!has_space_before) {
        int count = (int)(sizeof(commands) / sizeof(commands[0]));
        for (int i = 0; i < count; i++) {
            autocomplete_consider(&ctx, commands[i], 0);
        }
    } else {
        int last_slash = -1;
        for (int i = 0; i < word_len; i++) {
            if (prefix[i] == '/') last_slash = i;
        }

        char directory[80];
        int directory_len = last_slash + 1;
        for (int i = 0; i < directory_len; i++) {
            directory[i] = prefix[i];
        }
        directory[directory_len] = '\0';

        ctx.prefix = prefix + directory_len;
        ctx.prefix_len = word_len - directory_len;
        vfs_visit_directory(directory, vfs_autocomplete_visitor, &ctx);
    }

    if (ctx.matches == 0) return;

    for (int i = ctx.prefix_len; i < ctx.common_len; i++) {
        line_editor_insert_char(ctx.common[i]);
    }
    if (ctx.matches == 1) {
        if (ctx.is_dir) {
            line_editor_insert_char('/');
        } else if (!has_space_before) {
            line_editor_insert_char(' ');
        }
    }
}

void command_history_reset_navigation(void) {
    command_history_position = command_history_count;
    command_history_has_draft = 0;
}

void command_history_record(const char *command) {
    if (!command[0]) {
        command_history_reset_navigation();
        return;
    }

    if (command_history_count && strcmp(command_history[command_history_count - 1], command) == 0) {
        command_history_reset_navigation();
        return;
    }

    if (command_history_count == COMMAND_HISTORY_SIZE) {
        for (unsigned int i = 1; i < COMMAND_HISTORY_SIZE; i++) {
            strcpy(command_history[i - 1], command_history[i]);
        }
        command_history_count--;
    }

    strcpy(command_history[command_history_count++], command);
    command_history_reset_navigation();
}

void command_history_previous(void) {
    if (!command_history_count) return;

    if (command_history_position == command_history_count) {
        strcpy(command_history_draft, command_buffer);
        command_history_has_draft = 1;
    }
    if (command_history_position > 0) command_history_position--;

    replace_current_command(command_history[command_history_position]);
}

void command_history_next(void) {
    if (command_history_position >= command_history_count) return;

    command_history_position++;
    if (command_history_position == command_history_count) {
        replace_current_command(command_history_has_draft ? command_history_draft : "");
        command_history_has_draft = 0;
    } else {
        replace_current_command(command_history[command_history_position]);
    }
}

void command_history_cancel_navigation(void) {
    command_history_reset_navigation();
}

void command_history_print(void) {
    if (command_history_count == 0) {
        print("(empty history)\n", 0x07);
        return;
    }
    for (unsigned int i = 0; i < command_history_count; i++) {
        char num[4];
        num[0] = (char)('1' + i);
        num[1] = ':';
        num[2] = ' ';
        num[3] = '\0';
        print(num, 0x07);
        print(command_history[i], 0x0F);
        print("\n", 0x07);
    }
}
