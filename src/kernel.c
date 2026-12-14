#include <sys/cpu.h>
#include <sys/sysrecurses.h>
#include <sys/screen.h>
#include <sys/functions.h>
#include <sys/variables.h>
#include <sys/hardware.h>
#include <sys/keyboard.h>
#include <sys/iso9660.h>
#include <sys/interrupts.h>
#include <sys/memory.h>
#include <sys/serial.h>
#include <sys/line_editor.h>
#include <sys/commands.h>

void kernel_main(unsigned int multiboot_magic, unsigned int multiboot_info) asm("kernel_main");

static int keyboard_extended_scancode;

static void process_scancode(unsigned char scancode) {
    if (scancode == 0xE0) {
        keyboard_extended_scancode = 1;
        return;
    }

    if (keyboard_extended_scancode) {
        keyboard_extended_scancode = 0;
        if (scancode & 0x80) return;
        if (scancode == 0x48) command_history_previous();
        else if (scancode == 0x50) command_history_next();
        return;
    }

    if (scancode == 0x2A || scancode == 0x36) {
        shift_pressed = 1;
    } else if (scancode == 0xAA || scancode == 0xB6) {
        shift_pressed = 0;
    } else if (!(scancode & 0x80)) {
        if (scancode == 0x1C) {
            execute_command();
        } else if (scancode == 0x0E) {
            if (buffer_idx > 0) {
                command_history_cancel_navigation();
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
        } else {
            char character = get_ascii(scancode, shift_pressed);
            if (character && buffer_idx < sizeof(command_buffer) - 1) {
                command_history_cancel_navigation();
                command_buffer[buffer_idx++] = character;
                command_buffer[buffer_idx] = '\0';
                put_char(character, 0x0F);
            }
        }
    }
}

void kernel_main(unsigned int multiboot_magic, unsigned int multiboot_info) {
    memory_init(multiboot_magic, multiboot_info);
    init_env_variables();
    serial_initialize();
    uptime_init();
    beep(200);
    clear_screen();
    
    char cpu_name[50];
    char mem_str[12];
    get_cpu_name(cpu_name);

    print("1024OS v", 0x0F); print(get_env_var("version"), 0x0F); print("\n", 0x0F);
    print("kernel: 1024 ", 0x0F); print(get_env_var("kernel"), 0x0F); print("\n", 0x0F);
    print("cpu0: ", 0x0F); print(cpu_name, 0x0F); print("\n", 0x0F);
    print("usable mem = ", 0x0F);
    if (has_usable_memory_info()) {
        itoa(get_usable_ram_mb(), mem_str);
        print(mem_str, 0x0F); print(" MiB\n", 0x0F);
    } else {
        print("unavailable (no Multiboot memory map)\n", 0x0C);
    }
    print("init: iniciando\n", 0x0F);
    print("init: pantalla limpiada\n", 0x0F);
    print("Bienvenido a ", 0x0F); print("1024OS", 0x0A); print("!\n", 0x0F);
    interrupts_initialize();
    if (iso9660_initialize()) {
        print("init: ISO9660 listo (solo lectura)\n", 0x0A);
    } else {
        print("init: CD-ROM ISO9660 no disponible\n", 0x0E);
    }
    print("-> ", 0x07);
    asm volatile ("sti");

    while(1) {
        unsigned char sc;
        while (keyboard_queue_pop(&sc)) process_scancode(sc);

        asm volatile ("cli" ::: "memory");
        if (keyboard_queue_has_data()) {
            asm volatile ("sti" ::: "memory");
        } else {
            asm volatile ("sti; hlt" ::: "memory");
        }
    }
}
