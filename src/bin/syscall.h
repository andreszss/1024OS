#ifndef BIN_SYSCALL_H
#define BIN_SYSCALL_H

#define SYS_WRITE 1
#define SYS_REBOOT 4

static inline void sys_write(const char *msg, unsigned int attr) {
    asm volatile("int $0x80" : : "a"(SYS_WRITE), "b"(msg), "c"(attr));
}

static inline void sys_reboot(void) {
    asm volatile("int $0x80" : : "a"(SYS_REBOOT));
}

#endif
