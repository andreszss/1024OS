#ifndef LINE_EDITOR_H
#define LINE_EDITOR_H

#define COMMAND_HISTORY_SIZE 8

void command_history_reset_navigation(void);
void command_history_record(const char *command);
void command_history_previous(void);
void command_history_next(void);
void command_history_cancel_navigation(void);

#endif
