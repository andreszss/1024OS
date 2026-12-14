#ifndef TASK_H
#define TASK_H

#define MAX_TASKS 8

void task_init(void);
int task_spawn(const char *name, void (*entry)(void));
int task_kill(int pid);
int task_current_pid(void);
unsigned int task_schedule(unsigned int current_esp);
void task_list(void);
void task_demo_worker(void);

#endif
