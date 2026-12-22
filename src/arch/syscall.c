#include <arch/syscall.h>
#include <arch/cpu.h>
#include <kernel/task.h>
#include <lib/functions.h>

int syscall_handler(unsigned int num, unsigned int arg1, unsigned int arg2) {
    if (num == SYS_WRITE) {
        const char *str = (const char *)arg1;
        unsigned char color = (unsigned char)(arg2 ? arg2 : 0x0F);
        if (str) print(str, color);
        return 0;
    }
    if (num == SYS_GETPID) {
        return task_current_pid();
    }
    if (num == SYS_EXIT) {
        int pid = task_current_pid();
        if (pid > 0) task_kill(pid);
        return (int)arg1;
    }
    if (num == SYS_REBOOT) {
        asm volatile("cli");
        outb(0x64, 0xFE);
        for (;;) asm volatile("hlt");
    }
    return -1;
}
