#include "syscall.h"

int _start(void) {
    sys_write("Made mainly by: Andresqwq\n", 0x0B);
    sys_write("With help from: ElmichiYT\n", 0x0B);
    return 0;
}
