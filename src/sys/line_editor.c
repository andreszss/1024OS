#include <sys/line_editor.h>
#include <sys/functions.h>
#include <sys/screen.h>
#include <sys/sysrecurses.h>

static char command_history[COMMAND_HISTORY_SIZE][80];
static char command_history_draft[80];
static unsigned int command_history_count;
static unsigned int command_history_position;
static int command_history_has_draft;

static void clear_current_command_line(void) {
    while (buffer_idx > 0) {
        buffer_idx--;
        if (term_x == 0) {
            if (term_y > 0) {
                term_y--;
                term_x = 79;
            }
        } else {
            term_x--;
        }

        unsigned int cell = (unsigned int)(term_y * 80 + term_x) * 2;
        video_memory[cell] = ' ';
        video_memory[cell + 1] = 0x07;
        update_cursor();
    }
    command_buffer[0] = '\0';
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
    buffer_idx = length;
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

    if (command_history_count &&
        strcmp(command_history[command_history_count - 1], command) == 0) {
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
