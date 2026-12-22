#define SYS_WRITE 1

static void sys_write(const char *msg, unsigned int attr) {
    asm volatile("int $0x80" : : "a"(SYS_WRITE), "b"(msg), "c"(attr));
}

int _start(void) {
    sys_write("Made mainly by: Andresqwq\n", 0x0B);
    sys_write("With help from: ElmichiYT\n", 0x0B);
    return 0;
}
