#ifndef BIN_SYSCALL_H
#define BIN_SYSCALL_H

#define SYS_WRITE 1

static inline void sys_write(const char *msg, unsigned int attr) {
    asm volatile("int $0x80" : : "a"(SYS_WRITE), "b"(msg), "c"(attr));
}

#endif
