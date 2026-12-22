#include "syscall.h"

int _start(void) {
    sys_write("Hello from /bin/hello (ELF)!\n", 0x0A);
    return 0;
}
