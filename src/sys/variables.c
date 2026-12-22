#include <sys/variables.h>
#include <sys/functions.h>

EnvironmentVariable env_vars[MAX_VARS];
int env_var_count = 0;

void get_cpu_vendor(char *buffer) {
    unsigned int eax, ebx, ecx, edx;
    asm volatile ("cpuid"
                  : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                  : "a"(0));

    ((unsigned int*)buffer)[0] = ebx;
    ((unsigned int*)buffer)[1] = edx;
    ((unsigned int*)buffer)[2] = ecx;
    buffer[12] = '\0';
}

void init_env_variables(void) {
    env_var_count = 0;

    strcpy(env_vars[0].name, "version");
    strcpy(env_vars[0].value, "0.6");

    strcpy(env_vars[1].name, "kernel");
    strcpy(env_vars[1].value, "0.3-rc1");

    strcpy(env_vars[2].name, "device");
    strcpy(env_vars[2].value, "PC x86 (Compatible)");

    strcpy(env_vars[3].name, "cpu_arch");
    get_cpu_vendor(env_vars[3].value);

    strcpy(env_vars[4].name, "PS1");
    strcpy(env_vars[4].value, "\\w -> ");

    env_var_count = 6;
    strcpy(env_vars[5].name, "PATH");
    strcpy(env_vars[5].value, "/bin");
}

const char* get_env_var(const char *name) {
    for (int i = 0; i < env_var_count; i++) {
        if (strcmp(env_vars[i].name, name) == 0) {
            return env_vars[i].value;
        }
    }
    return "";
}

int set_env_var(const char *name, const char *value) {
    if (!name || !value || !*name) return -1;

    unsigned int name_length = 0;
    while (name[name_length] && name_length < sizeof(env_vars[0].name)) {
        name_length++;
    }
    if (name_length >= sizeof(env_vars[0].name)) return -1;

    unsigned int value_length = 0;
    while (value[value_length] && value_length < sizeof(env_vars[0].value)) {
        value_length++;
    }
    if (value_length >= sizeof(env_vars[0].value)) return -1;

    for (int i = 0; i < env_var_count; i++) {
        if (strcmp(env_vars[i].name, name) == 0) {
            strcpy(env_vars[i].value, value);
            return 0;
        }
    }
    if (env_var_count < MAX_VARS) {
        strcpy(env_vars[env_var_count].name, name);
        strcpy(env_vars[env_var_count].value, value);
        env_var_count++;
        return 0;
    }
    return -1;
}

void expand_variables(const char *input, char *output) {
    int i = 0, j = 0;
    while (input[i] != '\0') {
        if (input[i] == '\\' && input[i + 1] == '$') {
            output[j++] = '$';
            i += 2;
        } else if (input[i] == '$') {
            i++;
            char var_name[32];
            int vk = 0;
            while (input[i] != '\0' && input[i] != ' ' && input[i] != ';' && input[i] != '&' && input[i] != '|' && input[i] != '$') {
                var_name[vk++] = input[i++];
            }
            var_name[vk] = '\0';

            const char *val = get_env_var(var_name);
            while (*val) {
                output[j++] = *val++;
            }
        } else {
            output[j++] = input[i++];
        }
    }
    output[j] = '\0';
}

void print_variables_help(void) {
    print("Available environment variables:\n", 0x0A);
    for (int i = 0; i < env_var_count; i++) {
        print("  $", 0x0B);
        print(env_vars[i].name, 0x0B);
        print(" = ", 0x07);
        print(env_vars[i].value, 0x0F);
        print("\n", 0x07);
    }
    print("\nYou can use VAR=value or export VAR=value; example: export PS1=\\w\\$ \n", 0x0E);
}
