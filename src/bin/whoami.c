#include "syscall.h"

int _start(void) {
    sys_write("root\n", 0x0F);
    return 0;
}
