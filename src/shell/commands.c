#include <arch/cpu.h>
#include <arch/gdt.h>
#include <arch/interrupts.h>
#include <arch/syscall.h>
#include <arch/sysrecurses.h>
#include <drivers/ata.h>
#include <drivers/fb.h>
#include <drivers/hardware.h>
#include <drivers/keyboard.h>
#include <drivers/mouse.h>
#include <drivers/serial.h>
#include <drivers/vga.h>
#include <exec/elf.h>
#include <fs/diskfs.h>
#include <fs/iso9660.h>
#include <fs/ramfs.h>
#include <fs/vfs.h>
#include <kernel/task.h>
#include <lib/functions.h>
#include <lib/variables.h>
#include <mm/heap.h>
#include <mm/memory.h>
#include <shell/commands.h>
#include <shell/line_editor.h>
#include <shell/nano.h>

int last_exit_status = 0;

#define COMMAND_ALIAS_LIMIT 8
#define COMMAND_ALIAS_NAME_SIZE 24
#define COMMAND_ALIAS_VALUE_SIZE 96
#define COMMAND_BUFFER_SIZE 128

typedef struct {
    char name[COMMAND_ALIAS_NAME_SIZE];
    char value[COMMAND_ALIAS_VALUE_SIZE];
} CommandAlias;

static CommandAlias command_aliases[COMMAND_ALIAS_LIMIT];
static int command_alias_count;
static int command_alias_expansion_depth;

static int command_alias_name_valid(const char *name) {
    if (!name || !*name) return 0;
    for (unsigned int i = 0; name[i]; i++) {
        char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
              (i > 0 && c >= '0' && c <= '9')))
            return 0;
    }
    return 1;
}

static int command_alias_find(const char *name) {
    for (int i = 0; i < command_alias_count; i++) {
        if (strcmp(command_aliases[i].name, name) == 0) return i;
    }
    return -1;
}

static void command_alias_print(const CommandAlias *alias) {
    print("alias ", 0x0B);
    print(alias->name, 0x0F);
    print("='", 0x07);
    print(alias->value, 0x0F);
    print("'\n", 0x07);
}

static int command_alias_set(char *arguments) {
    trim(arguments);
    if (!*arguments || strcmp(arguments, "-p") == 0) {
        for (int i = 0; i < command_alias_count; i++) {
            command_alias_print(&command_aliases[i]);
        }
        return 0;
    }

    char *equals = arguments;
    while (*equals && *equals != '=') equals++;
    if (!*equals) {
        int index = command_alias_find(arguments);
        if (index < 0) {
            print("alias: no such alias.\n", 0x0C);
            return 1;
        }
        command_alias_print(&command_aliases[index]);
        return 0;
    }

    *equals = '\0';
    trim(arguments);
    char *value = equals + 1;
    trim(value);
    unsigned int name_length = 0;
    unsigned int value_length = 0;
    while (arguments[name_length]) name_length++;
    while (value[value_length]) value_length++;

    if (!command_alias_name_valid(arguments) || name_length >= COMMAND_ALIAS_NAME_SIZE) {
        print("Usage: alias name='command'\n", 0x0E);
        return 1;
    }

    if (value_length >= 2 && (value[0] == '\'' || value[0] == '"')) {
        char quote = value[0];
        if (value[value_length - 1] != quote) {
            print("alias: unmatched quote.\n", 0x0C);
            return 1;
        }
        value[value_length - 1] = '\0';
        value++;
        value_length -= 2;
    } else if (value_length && (value[0] == '\'' || value[0] == '"')) {
        print("alias: unmatched quote.\n", 0x0C);
        return 1;
    }

    if (value_length >= COMMAND_ALIAS_VALUE_SIZE) {
        print("alias: command too long.\n", 0x0C);
        return 1;
    }
    int index = command_alias_find(arguments);
    if (index < 0) {
        if (command_alias_count >= COMMAND_ALIAS_LIMIT) {
            print("alias: alias limit reached.\n", 0x0C);
            return 1;
        }
        index = command_alias_count++;
    }
    strcpy(command_aliases[index].name, arguments);
    strcpy(command_aliases[index].value, value);
    return 0;
}

static int command_alias_remove(const char *name) {
    if (strcmp(name, "-a") == 0) {
        command_alias_count = 0;
        return 0;
    }
    if (!command_alias_name_valid(name)) {
        print("Usage: unalias name\n", 0x0E);
        return 1;
    }
    int index = command_alias_find(name);
    if (index < 0) {
        print("unalias: no such alias.\n", 0x0C);
        return 1;
    }
    for (int i = index; i < command_alias_count - 1; i++) {
        strcpy(command_aliases[i].name, command_aliases[i + 1].name);
        strcpy(command_aliases[i].value, command_aliases[i + 1].value);
    }
    command_alias_count--;
    return 0;
}

static int command_alias_expand(char *command) {
    unsigned int name_length = 0;
    while (command[name_length] && command[name_length] != ' ') name_length++;
    if (!name_length || name_length >= COMMAND_ALIAS_NAME_SIZE) return 0;

    char name[COMMAND_ALIAS_NAME_SIZE];
    for (unsigned int i = 0; i < name_length; i++) name[i] = command[i];
    name[name_length] = '\0';
    int index = command_alias_find(name);
    if (index < 0) return -1;

    if (command_alias_expansion_depth >= COMMAND_ALIAS_LIMIT) {
        print("alias: circular or too deep expansion.\n", 0x0C);
        return -2;
    }

    char expanded[COMMAND_BUFFER_SIZE];
    unsigned int output_length = 0;
    for (unsigned int i = 0; command_aliases[index].value[i]; i++) {
        if (output_length + 1 >= sizeof(expanded)) {
            print("alias: expanded command too long.\n", 0x0C);
            return -2;
        }
        expanded[output_length++] = command_aliases[index].value[i];
    }
    if (command[name_length]) {
        if (output_length + 1 >= sizeof(expanded)) {
            print("alias: expanded command too long.\n", 0x0C);
            return -2;
        }
        expanded[output_length++] = ' ';
        for (unsigned int i = name_length + 1; command[i]; i++) {
            if (output_length + 1 >= sizeof(expanded)) {
                print("alias: expanded command too long.\n", 0x0C);
                return -1;
            }
            expanded[output_length++] = command[i];
        }
    }
    expanded[output_length] = '\0';
    command_alias_expansion_depth++;
    int result = parse_and_execute_single(expanded);
    command_alias_expansion_depth--;
    return result;
}

static int command_resolve_ramfs_path(const char *path, char *resolved) {
    return vfs_resolve_ramfs_path(path, resolved, RAMFS_NAME_LEN);
}

typedef struct {
    char path[RAMFS_NAME_LEN];
    unsigned int depth;
} RamfsTreeContext;

static void command_tree_entry(const char *name, int is_dir, void *context) {
    const RamfsTreeContext *parent = (const RamfsTreeContext *)context;
    for (unsigned int i = 0; i < parent->depth; i++) print("  ", 0x07);
    print("|-- ", 0x07);
    print(name, is_dir ? 0x0B : 0x0F);
    if (is_dir) print("/", 0x0B);
    print("\n", 0x07);
    if (!is_dir) return;

    RamfsTreeContext child;
    child.depth = parent->depth + 1;
    unsigned int length = 0;
    while (parent->path[length]) {
        child.path[length] = parent->path[length];
        length++;
    }
    if (length) child.path[length++] = '/';
    for (unsigned int i = 0; name[i]; i++) {
        if (length + 1 >= sizeof(child.path)) {
            print("tree: path too long.\n", 0x0C);
            return;
        }
        child.path[length++] = name[i];
    }
    child.path[length] = '\0';
    if (ramfs_visit_directory(child.path, command_tree_entry, &child) != 0) {
        print("tree: error reading RAMFS directory.\n", 0x0C);
    }
}

static int command_ramfs_tree(const char *path) {
    char root[RAMFS_NAME_LEN];
    root[0] = '\0';
    if (path && *path && command_resolve_ramfs_path(path, root) != 0) {
        print("tree: invalid or too long path.\n", 0x0C);
        return 1;
    }
    if (!ramfs_is_directory(root)) {
        print("tree: directory not found.\n", 0x0C);
        return 1;
    }

    print("/", 0x0B);
    if (*root) {
        print("/", 0x07);
        print(root, 0x0B);
    }
    print("\n", 0x07);

    RamfsTreeContext context;
    context.depth = 0;
    unsigned int length = 0;
    while (root[length]) {
        context.path[length] = root[length];
        length++;
    }
    context.path[length] = '\0';
    if (ramfs_visit_directory(root, command_tree_entry, &context) != 0) {
        print("tree: error reading RAMFS directory.\n", 0x0C);
        return 1;
    }
    return 0;
}

static void iso_print_text_byte(unsigned char value) {
    if (value == '\r') return;
    if (value == '\n') {
        print("\n", 0x0F);
    } else if (value == '\t') {
        print("    ", 0x0F);
    } else if (value >= 32 && value <= 126) {
        char character[2] = {(char)value, '\0'};
        print(character, 0x0F);
    } else {
        print(".", 0x07);
    }
}

static void calc_skip_spaces(const char **input) {
    while (**input == ' ') (*input)++;
}

static int calc_parse_integer(const char **input, int *value) {
    int negative = 0;
    unsigned int magnitude = 0;
    unsigned int limit;

    if (**input == '+' || **input == '-') {
        negative = **input == '-';
        (*input)++;
    }
    limit = negative ? 2147483648u : 2147483647u;

    if (**input < '0' || **input > '9') return 0;
    do {
        unsigned int digit = (unsigned int)(**input - '0');
        if (magnitude > (limit - digit) / 10u) return 0;
        magnitude = magnitude * 10u + digit;
        (*input)++;
    } while (**input >= '0' && **input <= '9');

    if (negative) {
        *value = magnitude == 2147483648u ? (-2147483647 - 1) : -(int)magnitude;
    } else {
        *value = (int)magnitude;
    }
    return 1;
}

static int calc_evaluate(const char *input, int *result) {
    int left, right;
    char operation;
    calc_skip_spaces(&input);
    if (!calc_parse_integer(&input, &left)) return 1;

    calc_skip_spaces(&input);
    operation = *input++;
    if (operation != '+' && operation != '-' && operation != '*' && operation != 'x' &&
        operation != 'X' && operation != '/')
        return 1;

    calc_skip_spaces(&input);
    if (!calc_parse_integer(&input, &right)) return 1;
    calc_skip_spaces(&input);
    if (*input != '\0') return 1;

    switch (operation) {
    case '+':
        if ((right > 0 && left > 2147483647 - right) ||
            (right < 0 && left < (-2147483647 - 1) - right))
            return 3;
        *result = left + right;
        break;
    case '-':
        if ((right < 0 && left > 2147483647 + right) ||
            (right > 0 && left < (-2147483647 - 1) + right))
            return 3;
        *result = left - right;
        break;
    case '*':
    case 'x':
    case 'X':
        if (left > 0) {
            if ((right > 0 && left > 2147483647 / right) ||
                (right < 0 && right < (-2147483647 - 1) / left))
                return 3;
        } else if (left < 0) {
            if ((right > 0 && left < (-2147483647 - 1) / right) ||
                (right < 0 && right < 2147483647 / left))
                return 3;
        }
        *result = left * right;
        break;
    case '/':
        if (right == 0) return 2;
        if (left == (-2147483647 - 1) && right == -1) return 3;
        *result = left / right;
        break;
    }
    return 0;
}

static int pager_wait_key(void) {
    while (1) {
        unsigned char sc;
        if (keyboard_queue_pop(&sc)) {
            if (sc & 0x80) continue;
            if (sc == 0x10) return 1;               /* 'q' */
            if (sc == 0x1C || sc == 0x39) return 0; /* Enter or Space */
        }
        asm volatile("sti; hlt" ::: "memory");
    }
}

static int pager_print_line(const char *text, unsigned char color, int *lines) {
    print(text, color);
    (*lines)++;
    if (*lines >= 21) {
        print("-- More (Space/Enter: next, q: quit) --", 0x0E);
        int quit = pager_wait_key();
        print("\n", 0x07);
        *lines = 0;
        if (quit) return 1;
    }
    return 0;
}

static void ring3_demo_entry(void) {
    const char *msg = "Hello from Ring 3 (via int 0x80)!\n";
    asm volatile("int $0x80" : : "a"(SYS_WRITE), "b"(msg), "c"(0x0A));
    while (1) {
        /* Ring 3 cannot execute hlt; spin */
    }
}

int cmd_uname(const char *args) {
    int s = 0, r = 0, v = 0, m = 0;
    int i = 0;

    while (args[i] != '\0') {
        if (args[i] == ' ') {
            i++;
            continue;
        }

        if (args[i] == '-') {
            i++;
            if (args[i] == '\0' || args[i] == ' ') {
                print("Usage: uname [asrvm]\n", 0x0E);
                return 1;
            }
        }

        while (args[i] != '\0' && args[i] != ' ') {
            switch (args[i]) {
            case 'a':
                s = r = v = m = 1;
                break;
            case 's':
                s = 1;
                break;
            case 'r':
                r = 1;
                break;
            case 'v':
                v = 1;
                break;
            case 'm':
                m = 1;
                break;
            default: {
                char bad[2] = {args[i], '\0'};
                print("uname: invalid option -- ", 0x0C);
                print(bad, 0x0C);
                print("\n", 0x0C);
                print("Usage: uname [asrvm]\n", 0x0E);
                return 1;
            }
            }
            i++;
        }
    }

    if (!(s || r || v || m)) s = 1;

    int first = 1;
    if (s) {
        print("1024OS", 0x0F);
        first = 0;
    }
    if (r) {
        if (!first) print(" ", 0x0F);
        print(get_env_var("kernel"), 0x0F);
        first = 0;
    }
    if (v) {
        if (!first) print(" ", 0x0F);
        print(get_env_var("version"), 0x0F);
        first = 0;
    }
    if (m) {
        if (!first) print(" ", 0x0F);
        print("i386", 0x0F);
        first = 0;
    }
    print("\n", 0x0F);
    return 0;
}

static int command_diagnostics(void) {
    char cpu_name[50];
    char cpu_vendor[13];
    char number[12];

    get_cpu_name(cpu_name);
    get_cpu_vendor(cpu_vendor);
    print("CPU vendor: ", 0x0F);
    print(cpu_vendor, 0x0F);
    print("\nCPU name:   ", 0x0F);
    print(cpu_name, 0x0F);
    print("\n", 0x0F);

    if (has_usable_memory_info()) {
        itoa((int)get_usable_ram_mb(), number);
        print("RAM usable (boot memory map): ", 0x0F);
        print(number, 0x0F);
        print(" MiB\nRAM free (physical allocator): ", 0x0F);
        itoa((int)(get_free_frame_count() / 256u), number);
        print(number, 0x0F);
        print(" MiB\n", 0x0F);
    } else {
        print("RAM: unknown (no usable Multiboot memory map)\n", 0x0E);
    }

    FramebufferInfo framebuffer;
    if (fb_get_config(&framebuffer)) {
        print("Display: ", 0x0F);
        itoa((int)framebuffer.width, number);
        print(number, 0x0F);
        print("x", 0x0F);
        itoa((int)framebuffer.height, number);
        print(number, 0x0F);
        print(", ", 0x0F);
        itoa((int)framebuffer.bpp, number);
        print(number, 0x0F);
        print("-bpp framebuffer, ", 0x0F);
        if (framebuffer.red_size && framebuffer.green_size && framebuffer.blue_size) {
            print("RGB R", 0x0F);
            itoa((int)framebuffer.red_size, number);
            print(number, 0x0F);
            print("@", 0x0F);
            itoa((int)framebuffer.red_pos, number);
            print(number, 0x0F);
            print(" G", 0x0F);
            itoa((int)framebuffer.green_size, number);
            print(number, 0x0F);
            print("@", 0x0F);
            itoa((int)framebuffer.green_pos, number);
            print(number, 0x0F);
            print(" B", 0x0F);
            itoa((int)framebuffer.blue_size, number);
            print(number, 0x0F);
            print("@", 0x0F);
            itoa((int)framebuffer.blue_pos, number);
            print(number, 0x0F);
        } else {
            print("pixel layout unavailable", 0x0E);
        }
        print("\n", 0x0F);
    } else {
        print("Display: no active framebuffer (VGA text console)\n", 0x0E);
    }

    print("ATA primary master: ", 0x0F);
    if (ata_is_present()) {
        print("present\n", 0x0A);
    } else {
        print("not detected\n", 0x0E);
    }

    print("ISO9660/CD-ROM: ", 0x0F);
    if (iso9660_is_ready()) {
        print("ready\n", 0x0A);
    } else {
        print("not ready\n", 0x0E);
    }
    return 0;
}

int parse_and_execute_single(char *cmd_buf) {
    trim(cmd_buf);
    if (cmd_buf[0] == '\0') return 0;

    if (strcmp(cmd_buf, "alias") == 0) return command_alias_set(cmd_buf + 5);
    if (strncmp(cmd_buf, "alias ", 6) == 0) return command_alias_set(cmd_buf + 6);
    if (strcmp(cmd_buf, "unalias") == 0) {
        print("Usage: unalias name\n", 0x0E);
        return 1;
    }
    if (strncmp(cmd_buf, "unalias ", 8) == 0) {
        char *name = cmd_buf + 8;
        trim(name);
        if (strcmp(name, "-a") == 0) return command_alias_remove(name);
        for (unsigned int i = 0; name[i]; i++) {
            if (name[i] == ' ') {
                print("Usage: unalias name\n", 0x0E);
                return 1;
            }
        }
        return command_alias_remove(name);
    }

    int expansion_result = command_alias_expand(cmd_buf);
    if (expansion_result >= 0) return expansion_result;
    if (expansion_result == -2) return 1;

    for (int i = 0; cmd_buf[i] != '\0'; i++) {
        if (cmd_buf[i] == '|') {
            cmd_buf[i] = '\0';
            char *right = cmd_buf + i + 1;
            trim(cmd_buf);
            trim(right);
            if (*right == '\0') {
                print("Pipe: missing destination command.\n", 0x0C);
                return 1;
            }
            char *cap = (char *)kmalloc(2048);
            if (!cap) {
                print("Pipe: out of memory.\n", 0x0C);
                return 1;
            }
            unsigned int cap_len = 0;
            print_set_capture(cap, 2048, &cap_len);
            int rc = parse_and_execute_single(cmd_buf);
            print_set_capture(0, 0, 0);

            if (strcmp(right, "less") == 0) {
                int lines = 0;
                char line[82];
                unsigned int li = 0;
                for (unsigned int j = 0; j < cap_len; j++) {
                    line[li++] = cap[j];
                    if (cap[j] == '\n' || li >= sizeof(line) - 1) {
                        line[li] = '\0';
                        if (pager_print_line(line, 0x0F, &lines)) break;
                        li = 0;
                    }
                }
                if (li > 0) {
                    line[li] = '\0';
                    print(line, 0x0F);
                }
            } else if (strcmp(right, "head") == 0) {
                int lines = 0;
                for (unsigned int j = 0; j < cap_len && lines < 10; j++) {
                    put_char(cap[j], 0x0F);
                    if (cap[j] == '\n') lines++;
                }
            } else if (strcmp(right, "wc") == 0) {
                unsigned int lines = 0, words = 0;
                int in_word = 0;
                for (unsigned int j = 0; j < cap_len; j++) {
                    char c = cap[j];
                    if (c == '\n') lines++;
                    if (c == ' ' || c == '\n' || c == '\t' || c == '\r')
                        in_word = 0;
                    else if (!in_word) {
                        in_word = 1;
                        words++;
                    }
                }
                char num[12];
                itoa((int)lines, num);
                print(num, 0x0F);
                print(" lines, ", 0x07);
                itoa((int)words, num);
                print(num, 0x0F);
                print(" words, ", 0x07);
                itoa((int)cap_len, num);
                print(num, 0x0F);
                print(" bytes\n", 0x07);
            } else if (strncmp(right, "grep ", 5) == 0) {
                const char *pat = right + 5;
                unsigned int pat_len = 0;
                while (pat[pat_len]) pat_len++;
                char line[128];
                unsigned int li = 0;
                for (unsigned int j = 0; j < cap_len; j++) {
                    line[li++] = cap[j];
                    if (cap[j] == '\n' || li >= sizeof(line) - 1) {
                        line[li] = '\0';
                        int match = 0;
                        for (unsigned int k = 0; k + pat_len <= li; k++) {
                            if (strncmp(&line[k], pat, (int)pat_len) == 0) {
                                match = 1;
                                break;
                            }
                        }
                        if (match) print(line, 0x0F);
                        li = 0;
                    }
                }
            } else {
                print("Pipe: supported destinations: less, head, wc, grep.\n", 0x0E);
                rc = 1;
            }
            kfree(cap);
            return rc;
        }
    }

    for (int i = 0; cmd_buf[i] != '\0'; i++) {
        if (cmd_buf[i] == '>') {
            cmd_buf[i] = '\0';
            char *target = cmd_buf + i + 1;
            trim(cmd_buf);
            trim(target);
            if (*target == '\0') {
                print("Redirection: missing target file.\n", 0x0C);
                return 1;
            }
            char *cap = (char *)kmalloc(2048);
            if (!cap) {
                print("Redirection: out of memory.\n", 0x0C);
                return 1;
            }
            unsigned int cap_len = 0;
            print_set_capture(cap, 2048, &cap_len);
            int rc = parse_and_execute_single(cmd_buf);
            print_set_capture(0, 0, 0);
            char ramfs_path[RAMFS_NAME_LEN];
            if (command_resolve_ramfs_path(target, ramfs_path) != 0 ||
                ramfs_write(ramfs_path, cap) != 0) {
                print("Redirection: error writing to RAMFS.\n", 0x0C);
                rc = 1;
            }
            kfree(cap);
            return rc;
        }
    }

    int is_export = strcmp(cmd_buf, "export") == 0 || strncmp(cmd_buf, "export ", 7) == 0;
    char *assignment = cmd_buf;
    if (is_export) {
        assignment = cmd_buf + (cmd_buf[6] == ' ' ? 7 : 6);
        trim(assignment);
    }

    char *eq = 0;
    for (int i = 0; assignment[i] != '\0'; i++) {
        if (assignment[i] == '=') {
            eq = &assignment[i];
            break;
        }
    }

    if (eq != 0) {
        *eq = '\0';
        char *var_name = assignment;
        char *var_val = eq + 1;
        trim(var_name);
        trim(var_val);
        if (set_env_var(var_name, var_val) == 0) return 0;
        print("Variable: name/value too long or limit reached.\n", 0x0C);
        return 1;
    }
    if (is_export) {
        print("Usage: export NAME=value\n", 0x0E);
        return 1;
    }

    if (strcmp(cmd_buf, "help variables") == 0) {
        print_variables_help();
        return 0;
    }
    if (strcmp(cmd_buf, "help debug") == 0) {
        print("Debug commands:\n", 0x0E);
        print("  memtest / heaptest / irqtest\n", 0x0F);
        print("  syscalltest / ring3test / elftest\n", 0x0F);
        print("  vgatest / vgademo / vgaui / desktop / diskinfo\n", 0x0F);
        print("  dmesg / log / faulttest\n", 0x0F);
        return 0;
    }
    if (strcmp(cmd_buf, "help games") == 0) {
        print("Games:\n", 0x0E);
        print("  tetris   play Tetris in VGA Mode 13h.\n", 0x0F);
        return 0;
    }
    if (strcmp(cmd_buf, "help") == 0) {
        int lines = 0;
        if (pager_print_line("System and shell:\n", 0x0A, &lines)) return 0;
        if (pager_print_line("  clear / Ctrl+L    clears the screen.\n", 0x0F, &lines)) return 0;
        if (pager_print_line("  history           shows command history.\n", 0x0F, &lines))
            return 0;
        if (pager_print_line("  nano <file>       edits files in ramfs.\n", 0x0F, &lines)) return 0;
        if (pager_print_line("  alias / unalias   creates, lists or removes shell aliases.\n", 0x0F,
                             &lines))
            return 0;
        if (pager_print_line("  ps / spawn / kill manages kernel tasks.\n", 0x0F, &lines)) return 0;
        if (pager_print_line("  lsblk             lists block devices.\n", 0x0F, &lines)) return 0;
        if (pager_print_line("  diagnostics       reports detected hardware and devices.\n", 0x0F,
                             &lines))
            return 0;
        if (pager_print_line("  loadkeys <us|es>  changes keyboard layout.\n", 0x0F, &lines))
            return 0;
        if (pager_print_line("  fetch / uname / whoami / credits\n", 0x0F, &lines)) return 0;
        if (pager_print_line("  help variables    lists environment variables.\n", 0x0F, &lines))
            return 0;
        if (pager_print_line("  help games        lists available games.\n", 0x0F, &lines))
            return 0;
        if (pager_print_line("Utilities and clock:\n", 0x0A, &lines)) return 0;
        if (pager_print_line("  echo / calc / date / settime / beep\n", 0x0F, &lines)) return 0;
        if (pager_print_line("  reboot / poweroff\n", 0x0F, &lines)) return 0;
        if (pager_print_line("Files (FHS, /media/cdrom and /mnt/disk):\n", 0x0B, &lines)) return 0;
        if (pager_print_line("  ls [path] / cd / pwd / cat <file>\n", 0x0F, &lines)) return 0;
        if (pager_print_line("  less / head / wc / hexdump <file>\n", 0x0F, &lines)) return 0;
        if (pager_print_line("  touch / mkdir / write / rm / rmdir (in ramfs)\n", 0x0F, &lines))
            return 0;
        if (pager_print_line("  tree [path]       shows the directory tree.\n", 0x0F, &lines))
            return 0;
        if (pager_print_line("Pipes and redirection: cmd | less|head|wc , cmd > file\n", 0x07,
                             &lines))
            return 0;
        if (pager_print_line("Shortcuts: Tab (autocomplete), Arrows, Home/End, Del.\n", 0x07,
                             &lines))
            return 0;
        return 0;
    } else if (strcmp(cmd_buf, "dmesg") == 0 || strcmp(cmd_buf, "log") == 0) {
        klog_dump();
        return 0;
    } else if (strcmp(cmd_buf, "history") == 0) {
        command_history_print();
        return 0;
    } else if (strcmp(cmd_buf, "less") == 0) {
        print("Usage: less <file>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "less ", 5) == 0) {
        Iso9660Entry entry;
        if (!iso9660_is_ready() || iso9660_find_file(cmd_buf + 5, &entry) <= 0 ||
            (entry.flags & 0x02)) {
            print("less: file not found.\n", 0x0C);
            return 1;
        }
        unsigned char buf[512];
        unsigned int offset = 0;
        int lines = 0;
        while (offset < entry.size) {
            int bytes = iso9660_read_file(&entry, offset, buf, sizeof(buf));
            if (bytes <= 0) break;
            for (int i = 0; i < bytes; i++) {
                put_char((char)buf[i], 0x0F);
                if (buf[i] == '\n') {
                    lines++;
                    if (lines >= 21) {
                        print("-- More (Space/Enter: next, q: quit) --", 0x0E);
                        int quit = pager_wait_key();
                        print("\n", 0x07);
                        lines = 0;
                        if (quit) return 0;
                    }
                }
            }
            offset += (unsigned int)bytes;
        }
        return 0;
    } else if (strcmp(cmd_buf, "head") == 0) {
        print("Usage: head <file>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "head ", 5) == 0) {
        Iso9660Entry entry;
        if (!iso9660_is_ready() || iso9660_find_file(cmd_buf + 5, &entry) <= 0 ||
            (entry.flags & 0x02)) {
            print("head: file not found.\n", 0x0C);
            return 1;
        }
        unsigned char buf[512];
        int bytes = iso9660_read_file(&entry, 0, buf, sizeof(buf));
        int lines = 0;
        for (int i = 0; i < bytes && lines < 10; i++) {
            put_char((char)buf[i], 0x0F);
            if (buf[i] == '\n') lines++;
        }
        if (bytes > 0 && buf[bytes - 1] != '\n') print("\n", 0x07);
        return 0;
    } else if (strcmp(cmd_buf, "wc") == 0) {
        print("Usage: wc <file>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "wc ", 3) == 0) {
        Iso9660Entry entry;
        if (!iso9660_is_ready() || iso9660_find_file(cmd_buf + 3, &entry) <= 0 ||
            (entry.flags & 0x02)) {
            print("wc: file not found.\n", 0x0C);
            return 1;
        }
        unsigned char buf[512];
        unsigned int offset = 0, lines = 0, words = 0;
        int in_word = 0;
        while (offset < entry.size) {
            int bytes = iso9660_read_file(&entry, offset, buf, sizeof(buf));
            if (bytes <= 0) break;
            for (int i = 0; i < bytes; i++) {
                char c = (char)buf[i];
                if (c == '\n') lines++;
                if (c == ' ' || c == '\n' || c == '\t' || c == '\r') {
                    in_word = 0;
                } else if (!in_word) {
                    in_word = 1;
                    words++;
                }
            }
            offset += (unsigned int)bytes;
        }
        char num[12];
        itoa((int)lines, num);
        print(num, 0x0F);
        print(" lines, ", 0x07);
        itoa((int)words, num);
        print(num, 0x0F);
        print(" words, ", 0x07);
        itoa((int)entry.size, num);
        print(num, 0x0F);
        print(" bytes\n", 0x07);
        return 0;
    } else if (strcmp(cmd_buf, "hexdump") == 0) {
        print("Usage: hexdump <file>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "hexdump ", 8) == 0) {
        static const char hex[] = "0123456789ABCDEF";
        Iso9660Entry entry;
        if (!iso9660_is_ready() || iso9660_find_file(cmd_buf + 8, &entry) <= 0 ||
            (entry.flags & 0x02)) {
            print("hexdump: file not found.\n", 0x0C);
            return 1;
        }
        unsigned char buf[128];
        int bytes = iso9660_read_file(&entry, 0, buf, sizeof(buf));
        for (int i = 0; i < bytes; i += 16) {
            for (int j = 0; j < 16 && i + j < bytes; j++) {
                put_char(hex[(buf[i + j] >> 4) & 0x0F], 0x0F);
                put_char(hex[buf[i + j] & 0x0F], 0x0F);
                put_char(' ', 0x07);
            }
            print(" |", 0x07);
            for (int j = 0; j < 16 && i + j < bytes; j++) {
                char c = (char)buf[i + j];
                put_char((c >= 32 && c <= 126) ? c : '.', 0x0A);
            }
            print("|\n", 0x07);
        }
        return 0;
    } else if (strcmp(cmd_buf, "ramls") == 0) {
        ramfs_ls();
        return 0;
    } else if (strcmp(cmd_buf, "nano") == 0) {
        return nano_run("");
    } else if (strncmp(cmd_buf, "nano ", 5) == 0) {
        return nano_run(cmd_buf + 5);
    } else if (strcmp(cmd_buf, "touch") == 0) {
        print("Usage: touch <file>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "touch ", 6) == 0) {
        char path[RAMFS_NAME_LEN];
        if (command_resolve_ramfs_path(cmd_buf + 6, path) != 0 || ramfs_touch(path) != 0) {
            print("touch: could not create file.\n", 0x0C);
            return 1;
        }
        return 0;
    } else if (strcmp(cmd_buf, "mkdir") == 0) {
        print("Usage: mkdir <directory>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "mkdir ", 6) == 0) {
        char path[RAMFS_NAME_LEN];
        if (command_resolve_ramfs_path(cmd_buf + 6, path) != 0 || ramfs_mkdir(path) != 0) {
            print("mkdir: could not create directory.\n", 0x0C);
            return 1;
        }
        return 0;
    } else if (strcmp(cmd_buf, "write") == 0) {
        print("Usage: write <file> <text>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "write ", 6) == 0) {
        char *arg = cmd_buf + 6;
        char *space = arg;
        while (*space && *space != ' ') space++;
        if (*space != ' ') {
            print("Usage: write <file> <text>\n", 0x0E);
            return 1;
        }
        *space = '\0';
        char path[RAMFS_NAME_LEN];
        if (command_resolve_ramfs_path(arg, path) != 0 || ramfs_write(path, space + 1) != 0) {
            print("write: error writing file.\n", 0x0C);
            return 1;
        }
        return 0;
    } else if (strcmp(cmd_buf, "ramcat") == 0) {
        print("Usage: ramcat <file>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "ramcat ", 7) == 0) {
        char path[RAMFS_NAME_LEN];
        if (command_resolve_ramfs_path(cmd_buf + 7, path) != 0 || ramfs_read(path) != 0) {
            print("ramcat: file not found.\n", 0x0C);
            return 1;
        }
        return 0;
    } else if (strcmp(cmd_buf, "rm") == 0) {
        print("Usage: rm <name>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "rm ", 3) == 0) {
        char path[RAMFS_NAME_LEN];
        if (command_resolve_ramfs_path(cmd_buf + 3, path) != 0 || ramfs_rm(path) != 0) {
            print("rm: not found or directory not empty.\n", 0x0C);
            return 1;
        }
        return 0;
    } else if (strcmp(cmd_buf, "rmdir") == 0) {
        print("Usage: rmdir <directory>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "rmdir ", 6) == 0) {
        char path[RAMFS_NAME_LEN];
        if (command_resolve_ramfs_path(cmd_buf + 6, path) != 0 || !*path ||
            !ramfs_is_directory(path) || ramfs_rm(path) != 0) {
            print("rmdir: directory not found or not empty.\n", 0x0C);
            return 1;
        }
        return 0;
    } else if (strcmp(cmd_buf, "tree") == 0) {
        return command_ramfs_tree("");
    } else if (strncmp(cmd_buf, "tree ", 5) == 0) {
        return command_ramfs_tree(cmd_buf + 5);
    } else if (strcmp(cmd_buf, "ps") == 0) {
        task_list();
        return 0;
    } else if (strcmp(cmd_buf, "top") == 0) {
        while (1) {
            clear_screen();
            print("1024OS top (press 'q' to quit)\n\n", 0x0E);
            task_list();
            for (int i = 0; i < 20; i++) {
                unsigned char sc;
                if (keyboard_queue_pop(&sc) && !(sc & 0x80) && sc == 0x10) {
                    return 0;
                }
                pit_sleep_ms(25);
            }
        }
    } else if (strcmp(cmd_buf, "spawn") == 0) {
        int pid = task_spawn("worker", task_demo_worker);
        if (pid < 0) {
            print("spawn: no free slots.\n", 0x0C);
            return 1;
        }
        char num[12];
        itoa(pid, num);
        print("Task started with PID ", 0x0A);
        print(num, 0x0F);
        print("\n", 0x07);
        return 0;
    } else if (strcmp(cmd_buf, "kill") == 0) {
        print("Usage: kill <pid>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "kill ", 5) == 0) {
        const char *p = cmd_buf + 5;
        int pid = 0;
        if (*p < '0' || *p > '9') {
            print("Usage: kill <pid>\n", 0x0E);
            return 1;
        }
        while (*p >= '0' && *p <= '9') {
            pid = pid * 10 + (*p - '0');
            p++;
        }
        if (task_kill(pid) != 0) {
            print("kill: PID not found or protected.\n", 0x0C);
            return 1;
        }
        print("Task terminated.\n", 0x0A);
        return 0;
    } else if (strcmp(cmd_buf, "syscalltest") == 0) {
        const char *msg = "Syscall SYS_WRITE OK! PID=";
        int pid = -1;
        asm volatile("int $0x80" : : "a"(SYS_WRITE), "b"(msg), "c"(0x0A));
        asm volatile("int $0x80" : "=a"(pid) : "a"(SYS_GETPID));
        char num[12];
        itoa(pid, num);
        print(num, 0x0F);
        print("\n", 0x07);
        return 0;
    } else if (strcmp(cmd_buf, "ring3test") == 0) {
        unsigned int *ustack = (unsigned int *)kmalloc(4096);
        unsigned int *kstack = (unsigned int *)kmalloc(4096);
        if (!ustack || !kstack) {
            print("ring3test: out of memory.\n", 0x0C);
            return 1;
        }
        tss_set_kernel_stack((unsigned int)(kstack + 1024));
        task_spawn("ring3_user", ring3_demo_entry);
        print("Ring 3 task launched (see ps).\n", 0x0A);
        (void)ustack;
        return 0;
    } else if (strcmp(cmd_buf, "diagnostics") == 0) {
        return command_diagnostics();
    } else if (strcmp(cmd_buf, "diskinfo") == 0) {
        if (ata_is_present()) {
            print("ATA Primary Master: present (PIO ready)\n", 0x0A);
        } else {
            print("ATA Primary Master: not detected\n", 0x0E);
        }
        return 0;
    } else if (strcmp(cmd_buf, "elftest") == 0) {
        /* Minimal ELF32 in memory: 52-byte Ehdr + 32-byte Phdr + 6-byte code (mov eax, 42; ret) */
        unsigned char *code_dest = (unsigned char *)kmalloc(64);
        if (!code_dest) return 1;
        unsigned int entry_addr = (unsigned int)code_dest;
        unsigned char elf_buf[90];
        for (int i = 0; i < 90; i++) elf_buf[i] = 0;
        elf_buf[0] = 0x7F;
        elf_buf[1] = 'E';
        elf_buf[2] = 'L';
        elf_buf[3] = 'F';
        elf_buf[4] = 1;
        elf_buf[5] = 1;
        elf_buf[6] = 1;
        elf_buf[16] = 2;
        elf_buf[18] = 3;
        elf_buf[20] = 1;
        *(unsigned int *)&elf_buf[24] = entry_addr;
        *(unsigned int *)&elf_buf[28] = 52;
        *(unsigned short *)&elf_buf[40] = 52;
        *(unsigned short *)&elf_buf[42] = 32;
        *(unsigned short *)&elf_buf[44] = 1;
        *(unsigned int *)&elf_buf[52] = 1;
        *(unsigned int *)&elf_buf[56] = 84;
        *(unsigned int *)&elf_buf[60] = entry_addr;
        *(unsigned int *)&elf_buf[64] = entry_addr;
        *(unsigned int *)&elf_buf[68] = 6;
        *(unsigned int *)&elf_buf[72] = 6;
        elf_buf[84] = 0xB8;
        elf_buf[85] = 42;
        elf_buf[86] = 0;
        elf_buf[87] = 0;
        elf_buf[88] = 0;
        elf_buf[89] = 0xC3;
        int ret = elf_load_and_run(elf_buf, sizeof(elf_buf));
        kfree(code_dest);
        char num[12];
        itoa(ret, num);
        print("elftest: ELF32 returned ", 0x0A);
        print(num, 0x0F);
        print("\n", 0x07);
        return 0;
    } else if (strcmp(cmd_buf, "loadkeys") == 0) {
        print("Current layout: ", 0x07);
        print(keyboard_get_layout(), 0x0F);
        print(" (usage: loadkeys <us|es>)\n", 0x07);
        return 0;
    } else if (strncmp(cmd_buf, "loadkeys ", 9) == 0) {
        if (keyboard_set_layout(cmd_buf + 9) != 0) {
            print("loadkeys: supported layouts: us, es\n", 0x0C);
            return 1;
        }
        print("Keyboard changed to: ", 0x0A);
        print(keyboard_get_layout(), 0x0F);
        print("\n", 0x07);
        return 0;
    } else if (strcmp(cmd_buf, "mkfs.disk") == 0) {
        if (diskfs_format() != 0) {
            print("mkfs.disk: error formatting ATA.\n", 0x0C);
            return 1;
        }
        print("Disk /mnt/disk formatted.\n", 0x0A);
        return 0;
    } else if (strcmp(cmd_buf, "lsblk") == 0) {
        print("NAME   TYPE   FSTYPE   MOUNT/STATUS\n", 0x0B);
        print("ata0   disk   diskfs   ", 0x0F);
        print(ata_is_present() ? "/mnt/disk (rw)\n" : "not detected\n",
              ata_is_present() ? 0x0A : 0x0E);
        print("cd0    rom    iso9660  ", 0x0F);
        print(iso9660_is_ready() ? "/ (ro)\n" : "no media\n", iso9660_is_ready() ? 0x0A : 0x0E);
        print("ram0   ramfs  ramfs    /root (rw)\n", 0x0A);
        return 0;
    } else if (strcmp(cmd_buf, "vgaui") == 0) {
        vga_enter_mode13h();
        vga_clear(1);
        vga_fill_rect(20, 20, 280, 160, 7);
        vga_fill_rect(20, 20, 280, 20, 9);
        vga_draw_string(28, 22, "1024OS v0.6 - VGA + Mouse", 15);
        vga_draw_string(32, 56, "Move the mouse in QEMU", 0);
        vga_draw_string(32, 80, "Press 'q' to quit", 4);

        int prev_x = -1, prev_y = -1;
        while (1) {
            int mx, my;
            unsigned char btn;
            mouse_get_state(&mx, &my, &btn);
            if (mx != prev_x || my != prev_y) {
                if (prev_x >= 0) {
                    unsigned char bg =
                        (prev_x >= 20 && prev_x < 300 && prev_y >= 40 && prev_y < 180)  ? 7
                        : (prev_x >= 20 && prev_x < 300 && prev_y >= 20 && prev_y < 40) ? 9
                                                                                        : 1;
                    vga_fill_rect(prev_x, prev_y, 5, 5, bg);
                }
                vga_fill_rect(mx, my, 5, 5, (btn & 1) ? 12 : 14);
                prev_x = mx;
                prev_y = my;
            }
            unsigned char sc;
            if (keyboard_queue_pop(&sc) && !(sc & 0x80) &&
                (sc == 0x10 || sc == 0x01 || sc == 0x1C)) {
                break;
            }
            pit_sleep_ms(16);
        }
        vga_exit_to_text();
        return 0;
    } else if (strcmp(cmd_buf, "vgademo") == 0) {
        vga_enter_mode13h();
        for (int y = 0; y < VGA_HEIGHT; y++) {
            for (int x = 0; x < VGA_WIDTH; x++) {
                unsigned char c = (unsigned char)(((x >> 3) + (y >> 3)) & 0xFF);
                vga_put_pixel(x, y, c);
            }
        }
        vga_fill_rect(80, 60, 160, 80, 0);
        vga_fill_rect(84, 64, 152, 72, 15);
        for (int i = 0; i < 16; i++) {
            vga_fill_rect(90 + i * 9, 80, 8, 40, (unsigned char)i);
        }
        pager_wait_key();
        vga_exit_to_text();
        print("VGA Mode 13h (320x200x256) verified.\n", 0x0A);
        return 0;
    } else if (strcmp(cmd_buf, "vgatest") == 0) {
        vga_enter_mode13h();
        vga_clear(1);                        /* blue */
        vga_fill_rect(40, 30, 240, 140, 15); /* white box */
        vga_fill_rect(60, 50, 90, 40, 4);    /* red */
        vga_fill_rect(170, 50, 90, 40, 2);   /* green */
        vga_fill_rect(60, 110, 200, 40, 14); /* yellow */
        pager_wait_key();
        vga_exit_to_text();
        print("Text mode restored.\n", 0x0A);
        return 0;
    } else if (strcmp(cmd_buf, "clear") == 0) {
        clear_screen();
        return 0;
    } else if (strcmp(cmd_buf, "pwd") == 0) {
        vfs_pwd();
        return 0;
    } else if (strcmp(cmd_buf, "cd") == 0) {
        return vfs_cd("/") == 0 ? 0 : 1;
    } else if (strncmp(cmd_buf, "cd ", 3) == 0) {
        return vfs_cd(&cmd_buf[3]) == 0 ? 0 : 1;
    } else if (strcmp(cmd_buf, "ls") == 0 || strncmp(cmd_buf, "ls ", 3) == 0) {
        const char *path = cmd_buf[2] == ' ' ? &cmd_buf[3] : "";
        return vfs_ls(path) == 0 ? 0 : 1;
    } else if (strcmp(cmd_buf, "cat") == 0) {
        print("Usage: cat <file>\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "cat ", 4) == 0) {
        const char *path = &cmd_buf[4];
        const char *cwd = vfs_get_cwd();
        if (vfs_is_ram_path(path, 0) || strncmp(path, "/mnt/disk/", 10) == 0 ||
            vfs_is_ram_path(cwd, 0) || strcmp(cwd, "/mnt/disk") == 0) {
            return vfs_cat(path) == 0 ? 0 : 1;
        }
        Iso9660Entry entry;
        int found = iso9660_find_file(path, &entry);
        if (found < 0) {
            print("cat: error resolving ISO9660 path.\n", 0x0C);
            return 1;
        }
        if (!found) {
            print("cat: file not found.\n", 0x0C);
            return 1;
        }
        if (entry.flags & 0x02) {
            print("cat: the specified path is a directory.\n", 0x0C);
            return 1;
        }

        unsigned char buffer[ISO9660_BLOCK_SIZE];
        unsigned int offset = 0;
        unsigned char last_character = '\n';
        while (offset < entry.size) {
            int amount = iso9660_read_file(&entry, offset, buffer, sizeof(buffer));
            if (amount <= 0) {
                print("cat: error reading file from CD.\n", 0x0C);
                return 1;
            }
            for (int i = 0; i < amount; i++) {
                iso_print_text_byte(buffer[i]);
                last_character = buffer[i];
            }
            offset += (unsigned int)amount;
        }
        if (last_character != '\n') print("\n", 0x0F);
        return 0;
    } else if (strcmp(cmd_buf, "date") == 0) {
        char datetime[20];
        get_datetime_string(datetime);
        print(datetime, 0x0F);
        print(" (RTC)\n", 0x07);
        return 0;
    } else if (strcmp(cmd_buf, "settime") == 0) {
        print("Usage: settime HH:MM:SS (24-hour format)\n", 0x0E);
        return 1;
    } else if (strncmp(cmd_buf, "settime ", 8) == 0) {
        unsigned char hour, minute, second;
        if (!parse_time_string(&cmd_buf[8], &hour, &minute, &second)) {
            print("settime: invalid time. Use HH:MM:SS between 00:00:00 and 23:59:59.\n", 0x0C);
            return 1;
        }

        rtc_set_time(hour, minute, second);
        char datetime[20];
        get_datetime_string(datetime);
        print("RTC time updated: ", 0x0A);
        print(&datetime[11], 0x0A);
        print("\n", 0x0F);
        return 0;
    } else if (strcmp(cmd_buf, "beep") == 0) {
        print("BEEP!\n", 0x0A);
        beep(100);
        return 0;
    } else if (strncmp(cmd_buf, "calc", 4) == 0 && (cmd_buf[4] == '\0' || cmd_buf[4] == ' ')) {
        if (cmd_buf[4] == '\0') {
            print("Usage: calc <number> <+|-|x|/> <number>\n", 0x0E);
            return 1;
        }

        int result;
        int status = calc_evaluate(&cmd_buf[5], &result);
        if (status == 1) {
            print("Usage: calc <number> <+|-|x|/> <number>\n", 0x0E);
            return 1;
        }
        if (status == 2) {
            print("calc: cannot divide by zero.\n", 0x0C);
            return 1;
        }
        if (status == 3) {
            print("calc: result exceeds 32-bit range.\n", 0x0C);
            return 1;
        }

        char result_text[12];
        itoa(result, result_text);
        print(result_text, 0x0A);
        print("\n", 0x0F);
        return 0;
    } else if (strcmp(cmd_buf, "memtest") == 0) {
        unsigned int free_before = get_free_frame_count();
        unsigned int frame = allocate_physical_frame();
        if (!frame) {
            print("memtest: could not allocate a physical page.\n", 0x0C);
            return 1;
        }

        if (!free_physical_frame(frame) || get_free_frame_count() != free_before) {
            print("memtest: failed to free the physical page.\n", 0x0C);
            return 1;
        }

        print("memtest: page allocation and free OK.\n", 0x0A);
        return 0;
    } else if (strcmp(cmd_buf, "heaptest") == 0) {
        unsigned int free_before = get_free_frame_count();
        unsigned char *first = (unsigned char *)kmalloc(24);
        unsigned char *second = (unsigned char *)kmalloc(48);
        unsigned char *large = (unsigned char *)kmalloc(8192);
        if (!first || !second || !large) {
            if (first) kfree(first);
            if (second) kfree(second);
            if (large) kfree(large);
            print("heaptest: could not allocate memory.\n", 0x0C);
            return 1;
        }

        first[0] = 0xA5;
        first[23] = 0x5A;
        second[0] = 0x3C;
        second[47] = 0xC3;
        large[0] = 0x69;
        large[8191] = 0x96;
        int data_valid = first[0] == 0xA5 && first[23] == 0x5A && second[0] == 0x3C &&
                         second[47] == 0xC3 && large[0] == 0x69 && large[8191] == 0x96;
        int first_freed = kfree(first);
        int second_freed = kfree(second);
        int large_freed = kfree(large);
        if (!data_valid || !first_freed || !second_freed || !large_freed ||
            get_free_frame_count() != free_before) {
            print("heaptest: allocation, data or multi-page free failed.\n", 0x0C);
            return 1;
        }

        print("heaptest: small blocks and multi-page allocation OK.\n", 0x0A);
        return 0;
    } else if (strcmp(cmd_buf, "irqtest") == 0) {
        unsigned int start = pit_get_ticks();
        pit_sleep_ms(100);
        unsigned int elapsed = pit_get_ticks() - start;
        if (elapsed < 5) {
            print("irqtest: PIT did not generate enough interrupts.\n", 0x0C);
            return 1;
        }
        print("irqtest: IRQ0/PIT active (", 0x0A);
        char tick_count[12];
        itoa((int)elapsed, tick_count);
        print(tick_count, 0x0A);
        print(" ticks in 100 ms).\n", 0x0A);
        return 0;
    } else if (strcmp(cmd_buf, "faulttest") == 0) {
        print("faulttest: triggering division by zero; the kernel will halt.\n", 0x0C);
        asm volatile("xorl %%edx, %%edx\n\t"
                     "movl $1, %%eax\n\t"
                     "xorl %%ecx, %%ecx\n\t"
                     "divl %%ecx"
                     :
                     :
                     : "eax", "ecx", "edx");
        return 1;
    } else if (strcmp(cmd_buf, "reboot") == 0) {
        outb(0x64, 0xFE);
        return 0;
    } else if (strcmp(cmd_buf, "poweroff") == 0) {
        print("Shutting down 1024OS...\n", 0x0C);
        outw(0x604, 0x2000);
        outw(0x4004, 0x3400);
        outw(0xB004, 0x2000);
        outb(0x501, 0x31);
        outw(0x8900, 0x8900);
        print("System halted\n", 0x0C);
        halt();
        return 0;
    } else if (strcmp(cmd_buf, "fetch") == 0) {
        char cpu_name[50];
        get_cpu_name(cpu_name);

        char uptime[20];
        get_uptime_string(uptime);

        char ram_used_str[10], ram_total_str[10];
        if (has_usable_memory_info()) {
            itoa(get_used_ram_mb(), ram_used_str);
            itoa(get_usable_ram_mb(), ram_total_str);
        }

        print(" _    ___   ____   _  _   \n", 0x0B);
        print("/ |  / _ \\ |___ \\ | || |  \n", 0x0B);
        print("| | | | | |  __) || || |_ \n", 0x0B);
        print("| | | |_| | / __/ |__   _|\n", 0x0B);
        print("|_|  \\___/ |_____|   |_|  \n", 0x0B);
        print("--------------------------------------\n", 0x07);
        print("OS:            1024OS v", 0x0F);
        print(get_env_var("version"), 0x0F);
        print("\n", 0x0F);
        print("Kernel:        1024 ", 0x0F);
        print(get_env_var("kernel"), 0x0F);
        print("\n", 0x0F);
        print("Uptime:        ", 0x0F);
        print(uptime, 0x0F);
        print("\n", 0x0F);
        print("CPU:           ", 0x0F);
        print(cpu_name, 0x0F);
        print("\n", 0x0F);
        print("iGPU/GPU:      Generic VGA Compatible Adapter\n", 0x0F);
        print("RAM:           ", 0x0F);
        if (has_usable_memory_info()) {
            print(ram_used_str, 0x0F);
            print(" MiB / ", 0x0F);
            print(ram_total_str, 0x0F);
            print(" MiB\n", 0x0F);
        } else {
            print(" unknown (no Multiboot map)\n", 0x0C);
        }
        if (fb_is_active()) {
            unsigned int fb_w = 0, fb_h = 0;
            unsigned char fb_bpp = 0;
            char num[12];
            fb_get_info(&fb_w, &fb_h, &fb_bpp);
            print("Display:       Framebuffer ", 0x0F);
            itoa((int)fb_w, num);
            print(num, 0x0F);
            print("x", 0x0F);
            itoa((int)fb_h, num);
            print(num, 0x0F);
            print("x", 0x0F);
            itoa((int)fb_bpp, num);
            print(num, 0x0F);
            print("\n", 0x0F);
        } else {
            print("Display:       VGA Text Mode\n", 0x0F);
        }
        print("Arch:          i386 (x86)\n", 0x0F);
        return 0;
    } else if (strncmp(cmd_buf, "echo ", 5) == 0) {
        print(&cmd_buf[5], 0x07);
        print("\n", 0x07);
        return 0;
    } else if (strcmp(cmd_buf, "echo") == 0) {
        print("Usage: echo <message>\n", 0x0E);
        return 1;
    } else if (strcmp(cmd_buf, "uname") == 0) {
        return cmd_uname("");
    } else if (strncmp(cmd_buf, "uname ", 6) == 0) {
        return cmd_uname(&cmd_buf[6]);
    }

    else if (strncmp(cmd_buf, "which ", 6) == 0) {
        const char *target = &cmd_buf[6];
        const char *path_env = get_env_var("PATH");
        if (!path_env || !*path_env) path_env = "/bin";
        int found = 0;
        while (*path_env) {
            char full[64];
            int fi = 0;
            while (*path_env && *path_env != ':' && fi < 50) {
                full[fi++] = *path_env++;
            }
            if (*path_env == ':') path_env++;
            if (fi == 0) continue;
            if (full[fi - 1] != '/') full[fi++] = '/';
            for (int ti = 0; target[ti] && target[ti] != ' ' && fi < 63; ti++) {
                full[fi++] = target[ti];
            }
            full[fi] = '\0';
            Iso9660Entry entry;
            if (iso9660_is_ready() && iso9660_find_file(full, &entry) > 0 &&
                !(entry.flags & 0x02)) {
                print(full, 0x0A);
                print("\n", 0x07);
                found = 1;
                break;
            }
        }
        if (!found) {
            print(target, 0x0C);
            print(": not found\n", 0x0C);
            return 1;
        }
        return 0;
    } else if (strcmp(cmd_buf, "which") == 0) {
        print("Usage: which <command>\n", 0x0E);
        return 1;
    }

    if (iso9660_is_ready()) {
        const char *path_env = get_env_var("PATH");
        if (!path_env || !*path_env) path_env = "/bin";
        while (*path_env) {
            char bin_path[64];
            int bi = 0;
            while (*path_env && *path_env != ':' && bi < 50) {
                bin_path[bi++] = *path_env++;
            }
            if (*path_env == ':') path_env++;
            if (bi == 0) continue;
            if (bin_path[bi - 1] != '/') bin_path[bi++] = '/';
            for (int ci = 0; cmd_buf[ci] && cmd_buf[ci] != ' ' && bi < 63; ci++) {
                bin_path[bi++] = cmd_buf[ci];
            }
            bin_path[bi] = '\0';
            Iso9660Entry entry;
            if (iso9660_find_file(bin_path, &entry) > 0 && !(entry.flags & 0x02) &&
                entry.size > 0) {
                unsigned char *buf = (unsigned char *)kmalloc(entry.size);
                if (buf) {
                    unsigned int off = 0;
                    while (off < entry.size) {
                        int n = iso9660_read_file(&entry, off, buf + off, entry.size - off);
                        if (n <= 0) break;
                        off += (unsigned int)n;
                    }
                    int ret = elf_load_and_run(buf, off);
                    kfree(buf);
                    return ret;
                }
            }
        }
    }

    print("Unknown command: ", 0x0C);
    print(cmd_buf, 0x0C);
    print("\n", 0x0C);
    return 1;
}

void print_prompt(void) {
    const char *ps1 = get_env_var("PS1");
    for (int i = 0; ps1[i] != '\0'; i++) {
        if (ps1[i] == '\\' && ps1[i + 1] == 'w') {
            print(vfs_get_cwd(), 0x0B);
            i++;
        } else {
            put_char(ps1[i], 0x07);
        }
    }
}

void execute_command() {
    command_buffer[buffer_idx] = '\0';
    command_history_record(command_buffer);
    print("\n", 0x07);

    if (buffer_idx > 0) {
        char expanded_buffer[256];
        expand_variables(command_buffer, expanded_buffer);

        char current_cmd[128];
        int c_idx = 0;
        int i = 0;

        while (expanded_buffer[i] != '\0') {
            if (expanded_buffer[i] == ';') {
                current_cmd[c_idx] = '\0';
                last_exit_status = parse_and_execute_single(current_cmd);
                c_idx = 0;
                i++;
            } else if (expanded_buffer[i] == '&' && expanded_buffer[i + 1] == '&') {
                current_cmd[c_idx] = '\0';
                last_exit_status = parse_and_execute_single(current_cmd);
                c_idx = 0;
                i += 2;
                if (last_exit_status != 0) break;
            } else if (expanded_buffer[i] == '|' && expanded_buffer[i + 1] == '|') {
                current_cmd[c_idx] = '\0';
                last_exit_status = parse_and_execute_single(current_cmd);
                c_idx = 0;
                i += 2;
                if (last_exit_status == 0) break;
            } else {
                current_cmd[c_idx++] = expanded_buffer[i++];
            }
        }

        if (c_idx > 0) {
            current_cmd[c_idx] = '\0';
            last_exit_status = parse_and_execute_single(current_cmd);
        }
    }

    print_prompt();
    buffer_idx = 0;
    command_buffer[0] = '\0';
}
