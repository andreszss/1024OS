#ifndef COMMANDS_H
#define COMMANDS_H

int cmd_uname(const char *args);
int parse_and_execute_single(char *cmd_buf);
void execute_command(void);
void print_prompt(void);

#endif
