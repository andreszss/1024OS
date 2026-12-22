#ifndef SYSCALL_H
#define SYSCALL_H

#define SYS_WRITE 1
#define SYS_GETPID 2
#define SYS_EXIT 3
#define SYS_REBOOT 4

int syscall_handler(unsigned int num, unsigned int arg1, unsigned int arg2) asm("syscall_handler");

#endif
