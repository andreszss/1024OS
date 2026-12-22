#include "syscall.h"

int _start(void) {
    sys_write("uid=0(root) gid=0(root)\n", 0x0F);
    return 0;
}
