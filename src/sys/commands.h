#ifndef COMMANDS_H
#define COMMANDS_H

#include <sys/hardware.h>
#include <sys/heap.h>
#include <sys/interrupts.h>
#include <sys/line_editor.h>

int last_exit_status = 0;

int cmd_uname(const char *args) {
    int s = 0, r = 0, v = 0, m = 0;
    int i = 0;

    while (args[i] != '\0') {
        if (args[i] == ' ') { i++; continue; }

        if (args[i] == '-') {
            i++;
            if (args[i] == '\0' || args[i] == ' ') {
                print("Uso: uname [asrvm]\n", 0x0E);
                return 1;
            }
        }

        while (args[i] != '\0' && args[i] != ' ') {
            switch (args[i]) {
                case 'a': s = r = v = m = 1; break;
                case 's': s = 1; break;
                case 'r': r = 1; break;
                case 'v': v = 1; break;
                case 'm': m = 1; break;
                default: {
                    char bad[2] = { args[i], '\0' };
                    print("uname: opcion invalida -- ", 0x0C);
                    print(bad, 0x0C);
                    print("\n", 0x0C);
                    print("Uso: uname [asrvm]\n", 0x0E);
                    return 1;
                }
            }
            i++;
        }
    }

    if (!(s || r || v || m)) s = 1;

    int first = 1;
    if (s) { print("1024OS", 0x0F); first = 0; }
    if (r) { if (!first) print(" ", 0x0F); print(get_env_var("kernel"), 0x0F); first = 0; }
    if (v) { if (!first) print(" ", 0x0F); print(get_env_var("version"), 0x0F); first = 0; }
    if (m) { if (!first) print(" ", 0x0F); print("i386", 0x0F); first = 0; }
    print("\n", 0x0F);
    return 0;
}

int parse_and_execute_single(char *cmd_buf) {
    trim(cmd_buf);
    if (cmd_buf[0] == '\0') return 0;

    char *eq = 0;
    for (int i = 0; cmd_buf[i] != '\0'; i++) {
        if (cmd_buf[i] == '=') {
            eq = &cmd_buf[i];
            break;
        }
    }

    if (eq != 0) {
        *eq = '\0';
        char *var_name = cmd_buf;
        char *var_val = eq + 1;
        trim(var_name);
        trim(var_val);
        set_env_var(var_name, var_val);
        return 0;
    }

    if (strcmp(cmd_buf, "help variables") == 0) {
        print_variables_help();
        return 0;
    }
    if (strcmp(cmd_buf, "help") == 0) {
        print("Comandos:\n", 0x0A);
        print("help: muestra esto.\n", 0x0F);
        print("help variables: muestra las variables de entorno.\n", 0x0F);
        print("clear: limpiar la pantalla.\n", 0x0F);
        print("beep: suena un pitido.\n", 0x0F);
        print("memtest: prueba asignacion y liberacion de una pagina.\n", 0x0F);
        print("heaptest: prueba kmalloc y kfree.\n", 0x0F);
        print("irqtest: prueba el temporizador PIT.\n", 0x0F);
        print("faulttest: provoca una excepcion fatal de prueba.\n", 0x0F);
        print("fetch: muestra la info del sistema.\n", 0x0F);
        print("uname: muestra el nombre y version del sistema (-a -s -r -v -m).\n", 0x0F);
        print("poweroff: apaga el equipo.\n", 0x0F);
        print("reboot: reinicia el equipo.\n", 0x0F);
        print("credits: muestra los creditos.\n", 0x0F);
        print("whoami: muestra quien eres.\n", 0x0F);
        print("echo: muestra lo que escribes.\n", 0x0F);
        print("Flecha arriba/abajo: historial de comandos.\n", 0x0F);
        return 0;
    } 
    else if (strcmp(cmd_buf, "clear") == 0) {
        clear_screen();
        return 0;
    }
    else if (strcmp(cmd_buf, "beep") == 0) {
        print("BEEP!\n", 0x0A);
        beep(100);
        return 0;
    }
    else if (strcmp(cmd_buf, "memtest") == 0) {
        unsigned int free_before = get_free_frame_count();
        unsigned int frame = allocate_physical_frame();
        if (!frame) {
            print("memtest: no se pudo asignar una pagina fisica.\n", 0x0C);
            return 1;
        }

        if (!free_physical_frame(frame) || get_free_frame_count() != free_before) {
            print("memtest: fallo al liberar la pagina fisica.\n", 0x0C);
            return 1;
        }

        print("memtest: asignacion y liberacion de pagina OK.\n", 0x0A);
        return 0;
    }
    else if (strcmp(cmd_buf, "heaptest") == 0) {
        unsigned int free_before = get_free_frame_count();
        unsigned char *first = (unsigned char *)kmalloc(24);
        unsigned char *second = (unsigned char *)kmalloc(48);
        unsigned char *large = (unsigned char *)kmalloc(8192);
        if (!first || !second || !large) {
            if (first) kfree(first);
            if (second) kfree(second);
            if (large) kfree(large);
            print("heaptest: no se pudo asignar memoria.\n", 0x0C);
            return 1;
        }

        first[0] = 0xA5;
        first[23] = 0x5A;
        second[0] = 0x3C;
        second[47] = 0xC3;
        large[0] = 0x69;
        large[8191] = 0x96;
        int data_valid = first[0] == 0xA5 && first[23] == 0x5A &&
                         second[0] == 0x3C && second[47] == 0xC3 &&
                         large[0] == 0x69 && large[8191] == 0x96;
        int first_freed = kfree(first);
        int second_freed = kfree(second);
        int large_freed = kfree(large);
        if (!data_valid || !first_freed || !second_freed || !large_freed ||
            get_free_frame_count() != free_before) {
            print("heaptest: fallo de asignacion, datos o liberacion multi-pagina.\n", 0x0C);
            return 1;
        }

        print("heaptest: bloques pequenos y asignacion multi-pagina OK.\n", 0x0A);
        return 0;
    }
    else if (strcmp(cmd_buf, "irqtest") == 0) {
        unsigned int start = pit_get_ticks();
        pit_sleep_ms(100);
        unsigned int elapsed = pit_get_ticks() - start;
        if (elapsed < 5) {
            print("irqtest: el PIT no genero suficientes interrupciones.\n", 0x0C);
            return 1;
        }
        print("irqtest: IRQ0/PIT activo (", 0x0A);
        char tick_count[12];
        itoa((int)elapsed, tick_count);
        print(tick_count, 0x0A);
        print(" ticks en 100 ms).\n", 0x0A);
        return 0;
    }
    else if (strcmp(cmd_buf, "faulttest") == 0) {
        print("faulttest: provocando division por cero; el kernel se detendra.\n", 0x0C);
        asm volatile (
            "xorl %%edx, %%edx\n\t"
            "movl $1, %%eax\n\t"
            "xorl %%ecx, %%ecx\n\t"
            "divl %%ecx"
            :
            :
            : "eax", "ecx", "edx"
        );
        return 1;
    }
    else if (strcmp(cmd_buf, "reboot") == 0) {
        outb(0x64, 0xFE);
        return 0;
    }
    else if (strcmp(cmd_buf, "poweroff") == 0) {
        print("Apagando 1024OS...\n", 0x0C);
        outw(0x604, 0x2000);
        outw(0x4004, 0x3400);
        outw(0xB004, 0x2000);
        outb(0x501, 0x31);
        outw(0x8900, 0x8900);
        print("Sistema en estado halt\n", 0x0C);
        halt();
        return 0;
    }
    else if (strcmp(cmd_buf, "fetch") == 0) {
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
        print("OS:            1024OS v", 0x0F); print(get_env_var("version"), 0x0F); print("\n", 0x0F);
        print("Kernel:        1024 ", 0x0F); print(get_env_var("kernel"), 0x0F); print("\n", 0x0F);
        print("Uptime:        ", 0x0F); print(uptime, 0x0F); print("\n", 0x0F);
        print("CPU:           ", 0x0F); print(cpu_name, 0x0F); print("\n", 0x0F);
        print("iGPU/GPU:      Generic VGA Compatible Adapter\n", 0x0F);
        print("RAM:           ", 0x0F);
        if (has_usable_memory_info()) {
            print(ram_used_str, 0x0F); print(" MiB / ", 0x0F);
            print(ram_total_str, 0x0F); print(" MiB\n", 0x0F);
        } else {
            print(" desconocida (sin mapa Multiboot)\n", 0x0C);
        }
        print("Pantalla:      VGA Text Mode\n", 0x0F);
        print("Arch:          i386 (x86)\n", 0x0F);
        return 0;
    }
    else if (strcmp(cmd_buf, "credits") == 0) {
        print("Hecho principalmente por: Andresqwq\n", 0x0B);
	    print("Con ayuda de: ElmichiYT\n", 0x0B);
        beep(50);
        return 0;
    }
    else if (strcmp(cmd_buf, "whoami") == 0) {
        print("root\n", 0x0F);
        return 0;
    }
    else if (strncmp(cmd_buf, "echo ", 5) == 0) {
        print(&cmd_buf[5], 0x07);
        print("\n", 0x07);
        return 0;
    }
    else if (strcmp(cmd_buf, "echo") == 0) {
        print("Uso: echo <mensaje>\n", 0x0E);
        return 1;
    }
    else if (strcmp(cmd_buf, "uname") == 0) {
        return cmd_uname("");
    }
    else if (strncmp(cmd_buf, "uname ", 6) == 0) {
        return cmd_uname(&cmd_buf[6]);
    }

    print("Comando desconocido: ", 0x0C);
    print(cmd_buf, 0x0C);
    print("\n", 0x0C);
    return 1;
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
            }
            else if (expanded_buffer[i] == '&' && expanded_buffer[i+1] == '&') {
                current_cmd[c_idx] = '\0';
                last_exit_status = parse_and_execute_single(current_cmd);
                c_idx = 0;
                i += 2;
                if (last_exit_status != 0) break;
            }
            else if (expanded_buffer[i] == '|' && expanded_buffer[i+1] == '|') {
                current_cmd[c_idx] = '\0';
                last_exit_status = parse_and_execute_single(current_cmd);
                c_idx = 0;
                i += 2;
                if (last_exit_status == 0) break;
            }
            else {
                current_cmd[c_idx++] = expanded_buffer[i++];
            }
        }

        if (c_idx > 0) {
            current_cmd[c_idx] = '\0';
            last_exit_status = parse_and_execute_single(current_cmd);
        }
    }

    if (strcmp(command_buffer, "clear") != 0) {
        print("-> ", 0x07);
    }
    buffer_idx = 0;
    command_buffer[0] = '\0';
}

#endif
