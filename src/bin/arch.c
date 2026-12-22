#include "syscall.h"

int _start(void) {
    sys_write("i386\n", 0x0F);
    return 0;
}
