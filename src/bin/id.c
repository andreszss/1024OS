#define SYS_WRITE 1

static void sys_write(const char *msg, unsigned int attr) {
    asm volatile("int $0x80" : : "a"(SYS_WRITE), "b"(msg), "c"(attr));
}

int _start(void) {
    sys_write("uid=0(root) gid=0(root)\n", 0x0F);
    return 0;
}
