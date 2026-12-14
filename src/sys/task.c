#include <sys/task.h>
#include <sys/functions.h>
#include <sys/hardware.h>
#include <sys/interrupts.h>

typedef struct {
    int pid;
    const char *name;
    const char *state;
} KernelTask;

static KernelTask tasks[MAX_TASKS];
static int task_count = 0;

void task_init(void) {
    task_count = 0;
    tasks[task_count++] = (KernelTask){0, "kernel_idle", "RUN"};
    tasks[task_count++] = (KernelTask){1, "shell", "RUN"};
}

void task_list(void) {
    char num[12];
    unsigned int ticks = pit_get_ticks();
    print("PID  STATE  TICKS     NAME\n", 0x0B);
    for (int i = 0; i < task_count; i++) {
        itoa(tasks[i].pid, num);
        print(num, 0x0F);
        print("    ", 0x07);
        print(tasks[i].state, 0x0A);
        print("    ", 0x07);
        itoa((int)ticks, num);
        print(num, 0x0F);
        print("        ", 0x07);
        print(tasks[i].name, 0x0F);
        print("\n", 0x07);
    }
}
