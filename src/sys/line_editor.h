#ifndef LINE_EDITOR_H
#define LINE_EDITOR_H

#define COMMAND_HISTORY_SIZE 8

void command_history_reset_navigation(void);
void command_history_record(const char *command);
void command_history_previous(void);
void command_history_next(void);
void command_history_cancel_navigation(void);
void command_history_print(void);

void line_editor_reset(void);
void line_editor_insert_char(char character);
void line_editor_backspace(void);
void line_editor_delete(void);
void line_editor_move_left(void);
void line_editor_move_right(void);
void line_editor_move_home(void);
void line_editor_move_end(void);
void line_editor_clear_screen(void);
void line_editor_autocomplete(void);

#endif
