#ifndef VARIABLES_H
#define VARIABLES_H

#define MAX_VARS 16

typedef struct {
    char name[32];
    char value[64];
} EnvironmentVariable;

extern EnvironmentVariable env_vars[MAX_VARS];
extern int env_var_count;

void get_cpu_vendor(char *buffer);
void init_env_variables(void);
const char *get_env_var(const char *name);
void set_env_var(const char *name, const char *value);
void expand_variables(const char *input, char *output);
void print_variables_help(void);

#endif
