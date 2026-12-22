#include <arch/interrupts.h>
#include <drivers/hardware.h>
#include <kernel/task.h>
#include <lib/functions.h>
#include <mm/heap.h>

typedef enum { TASK_UNUSED = 0, TASK_READY = 1, TASK_RUNNING = 2, TASK_DONE = 3 } TaskState;

typedef struct {
    int pid;
    char name[24];
    TaskState state;
    unsigned int esp;
    unsigned int *stack_base;
    unsigned int ticks;
} KernelTask;

static KernelTask tasks[MAX_TASKS];
static int current_task = -1;
static int next_pid = 1;
static volatile unsigned int demo_counter = 0;

static void task_trampoline(void (*entry)(void)) {
    entry();
    tasks[current_task].state = TASK_DONE;
    while (1) {
        asm volatile("hlt");
    }
}

void task_init(void) {
    for (int i = 0; i < MAX_TASKS; i++) {
        tasks[i].state = TASK_UNUSED;
        tasks[i].stack_base = 0;
        tasks[i].esp = 0;
        tasks[i].ticks = 0;
    }

    tasks[0].pid = 0;
    strcpy(tasks[0].name, "kernel_shell");
    tasks[0].state = TASK_RUNNING;
    tasks[0].stack_base = 0;
    tasks[0].esp = 0;
    tasks[0].ticks = 0;
    current_task = 0;
    next_pid = 1;
}

int task_spawn(const char *name, void (*entry)(void)) {
    asm volatile("cli");
    int slot = -1;
    for (int i = 1; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_UNUSED || tasks[i].state == TASK_DONE) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        asm volatile("sti");
        return -1;
    }

    if (tasks[slot].stack_base) {
        kfree(tasks[slot].stack_base);
        tasks[slot].stack_base = 0;
    }

    unsigned int *stack = (unsigned int *)kmalloc(4096);
    if (!stack) {
        asm volatile("sti");
        return -1;
    }

    unsigned int *sp = stack + 1024;
    *(--sp) = (unsigned int)entry;           /* argument to task_trampoline */
    *(--sp) = 0;                             /* fake return address */
    *(--sp) = 0x00000202u;                   /* EFLAGS (IF=1) */
    *(--sp) = 0x08u;                         /* CS */
    *(--sp) = (unsigned int)task_trampoline; /* EIP */

    /* pusha frame: EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI */
    for (int i = 0; i < 8; i++) {
        *(--sp) = 0;
    }

    tasks[slot].pid = next_pid++;
    int len = 0;
    while (name[len] && len < 23) {
        tasks[slot].name[len] = name[len];
        len++;
    }
    tasks[slot].name[len] = '\0';
    tasks[slot].stack_base = stack;
    tasks[slot].esp = (unsigned int)sp;
    tasks[slot].ticks = 0;
    tasks[slot].state = TASK_READY;

    asm volatile("sti");
    return tasks[slot].pid;
}

int task_kill(int pid) {
    if (pid <= 0) return -1; /* cannot kill kernel_shell (PID 0) */
    asm volatile("cli");
    for (int i = 1; i < MAX_TASKS; i++) {
        if (tasks[i].pid == pid &&
            (tasks[i].state == TASK_READY || tasks[i].state == TASK_RUNNING)) {
            tasks[i].state = TASK_DONE;
            if (tasks[i].stack_base) {
                kfree(tasks[i].stack_base);
                tasks[i].stack_base = 0;
            }
            asm volatile("sti");
            return 0;
        }
    }
    asm volatile("sti");
    return -1;
}

int task_current_pid(void) {
    return (current_task >= 0) ? tasks[current_task].pid : 0;
}

unsigned int task_schedule(unsigned int current_esp) {
    if (current_task < 0) return current_esp;

    tasks[current_task].ticks++;
    tasks[current_task].esp = current_esp;
    if (tasks[current_task].state == TASK_RUNNING) {
        tasks[current_task].state = TASK_READY;
    }

    int next = current_task;
    for (int i = 1; i <= MAX_TASKS; i++) {
        int candidate = (current_task + i) % MAX_TASKS;
        if (tasks[candidate].state == TASK_READY) {
            next = candidate;
            break;
        }
    }

    current_task = next;
    tasks[current_task].state = TASK_RUNNING;
    return tasks[current_task].esp;
}

void task_demo_worker(void) {
    while (1) {
        demo_counter++;
        asm volatile("hlt");
    }
}

void task_list(void) {
    char num[12];
    print("PID  STATE  TICKS     NAME\n", 0x0B);
    for (int i = 0; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_UNUSED) continue;
        itoa(tasks[i].pid, num);
        print(num, 0x0F);
        print("    ", 0x07);
        const char *st = (tasks[i].state == TASK_RUNNING) ? "RUN"
                         : (tasks[i].state == TASK_READY) ? "RDY"
                                                          : "END";
        print(st, tasks[i].state == TASK_RUNNING ? 0x0A : 0x0E);
        print("    ", 0x07);
        itoa((int)tasks[i].ticks, num);
        print(num, 0x0F);
        print("        ", 0x07);
        print(tasks[i].name, 0x0F);
        print("\n", 0x07);
    }
}
