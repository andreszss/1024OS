#include <sys/cpu.h>
#include <sys/sysrecurses.h>
#include <sys/screen.h>
#include <sys/functions.h>
#include <sys/variables.h>
#include <sys/hardware.h>
#include <sys/keyboard.h>
#include <sys/interrupts.h>
#include <sys/commands.h>

void kernel_main(unsigned int multiboot_magic, unsigned int multiboot_info) asm("kernel_main");

void kernel_main(unsigned int multiboot_magic, unsigned int multiboot_info) {
    memory_init(multiboot_magic, multiboot_info);
    init_env_variables();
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
    print("-> ", 0x07);
    interrupts_initialize();
    asm volatile ("sti");

    while(1) {
        unsigned char sc;
        while (keyboard_queue_pop(&sc)) {
            if (sc == 0x2A || sc == 0x36) {
                shift_pressed = 1;
            } 
            else if (sc == 0xAA || sc == 0xB6) {
                shift_pressed = 0;
            } 
            else if (!(sc & 0x80)) {
                if (sc == 0x1C) { 
                    execute_command();
                } else if (sc == 0x0E) { 
                    if (buffer_idx > 0) {
                        buffer_idx--; 
                        term_x--;
                        video_memory[(term_y * 80 + term_x) * 2] = ' ';
                        update_cursor();
                    }
                } else {
                    char c = get_ascii(sc, shift_pressed);
                    if (c && buffer_idx < 78) {
                        command_buffer[buffer_idx++] = c;
                        char s[2] = {c, 0};
                        print(s, 0x0F);
                    }
                }
            }
        }

        asm volatile ("cli" ::: "memory");
        if (keyboard_queue_has_data()) {
            asm volatile ("sti" ::: "memory");
        } else {
            asm volatile ("sti; hlt" ::: "memory");
        }
    }
}
