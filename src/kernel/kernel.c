#include <arch/cpu.h>
#include <arch/gdt.h>
#include <arch/interrupts.h>
#include <arch/paging.h>
#include <arch/sysrecurses.h>
#include <drivers/fb.h>
#include <drivers/hardware.h>
#include <drivers/keyboard.h>
#include <drivers/mouse.h>
#include <drivers/screen.h>
#include <drivers/serial.h>
#include <fs/iso9660.h>
#include <fs/ramfs.h>
#include <fs/vfs.h>
#include <kernel/task.h>
#include <lib/functions.h>
#include <lib/variables.h>
#include <mm/memory.h>
#include <shell/commands.h>
#include <shell/line_editor.h>

void kernel_main(unsigned int multiboot_magic, unsigned int multiboot_info) asm("kernel_main");

static int keyboard_extended_scancode;
static int ctrl_pressed;

static void process_scancode(unsigned char scancode) {
    if (scancode == 0xE0) {
        keyboard_extended_scancode = 1;
        return;
    }

    if (keyboard_extended_scancode) {
        keyboard_extended_scancode = 0;
        if (scancode & 0x80) return;
        if (scancode == 0x48)
            command_history_previous();
        else if (scancode == 0x50)
            command_history_next();
        else if (scancode == 0x4B)
            line_editor_move_left();
        else if (scancode == 0x4D)
            line_editor_move_right();
        else if (scancode == 0x47)
            line_editor_move_home();
        else if (scancode == 0x4F)
            line_editor_move_end();
        else if (scancode == 0x53)
            line_editor_delete();
        return;
    }

    if (scancode == 0x2A || scancode == 0x36) {
        shift_pressed = 1;
    } else if (scancode == 0xAA || scancode == 0xB6) {
        shift_pressed = 0;
    } else if (scancode == 0x1D) {
        ctrl_pressed = 1;
    } else if (scancode == 0x9D) {
        ctrl_pressed = 0;
    } else if (!(scancode & 0x80)) {
        if (ctrl_pressed && scancode == 0x26) {
            line_editor_clear_screen();
        } else if (scancode == 0x0F) {
            line_editor_autocomplete();
        } else if (scancode == 0x1C) {
            execute_command();
            line_editor_reset();
        } else if (scancode == 0x0E) {
            line_editor_backspace();
        } else {
            char character = get_ascii(scancode, shift_pressed);
            if (character) {
                line_editor_insert_char(character);
            }
        }
    }
}

void kernel_main(unsigned int multiboot_magic, unsigned int multiboot_info) {
    gdt_init();
    memory_init(multiboot_magic, multiboot_info);
    paging_init();
    ramfs_init();
    vfs_init();
    task_init();
    init_env_variables();
    serial_initialize();
    klog_write("[boot] serial COM1 initialized\n");
    uptime_init();
    klog_write("[boot] RTC uptime initialized\n");
    beep(200);
    clear_screen();

    char cpu_name[50];
    char mem_str[12];
    get_cpu_name(cpu_name);

    print("1024OS v", 0x0F);
    print(get_env_var("version"), 0x0F);
    print("\n", 0x0F);
    print("kernel: 1024 ", 0x0F);
    print(get_env_var("kernel"), 0x0F);
    print("\n", 0x0F);
    print("cpu0: ", 0x0F);
    print(cpu_name, 0x0F);
    print("\n", 0x0F);
    print("usable mem = ", 0x0F);
    if (has_usable_memory_info()) {
        itoa(get_usable_ram_mb(), mem_str);
        print(mem_str, 0x0F);
        print(" MiB\n", 0x0F);
    } else {
        print("unavailable (no Multiboot memory map)\n", 0x0C);
    }
    if (fb_is_active()) {
        unsigned int fb_w = 0, fb_h = 0;
        unsigned char fb_bpp = 0;
        char num[12];
        fb_get_info(&fb_w, &fb_h, &fb_bpp);
        print("boot: framebuffer ", 0x0F);
        itoa((int)fb_w, num);
        print(num, 0x0F);
        print("x", 0x0F);
        itoa((int)fb_h, num);
        print(num, 0x0F);
        print("x", 0x0F);
        itoa((int)fb_bpp, num);
        print(num, 0x0F);
        print("\n", 0x0F);
        klog_write("[boot] linear framebuffer active\n");
    }
    print("init: starting\n", 0x0F);
    print("init: screen cleared\n", 0x0F);
    print("Welcome to ", 0x0F);
    print("1024OS", 0x0A);
    print("!\n", 0x0F);
    interrupts_initialize();
    mouse_init();
    klog_write("[boot] IDT/PIC interrupts initialized\n");
    if (iso9660_initialize()) {
        print("init: ISO9660 ready (read-only)\n", 0x0A);
        klog_write("[boot] ISO9660 ready (read-only)\n");
    } else {
        print("init: CD-ROM ISO9660 not available\n", 0x0E);
        klog_write("[boot] ISO9660 not available\n");
    }
    print_prompt();
    asm volatile("sti");

    while (1) {
        unsigned char sc;
        while (keyboard_queue_pop(&sc)) process_scancode(sc);

        asm volatile("cli" ::: "memory");
        if (keyboard_queue_has_data()) {
            asm volatile("sti" ::: "memory");
        } else {
            asm volatile("sti; hlt" ::: "memory");
        }
    }
}
