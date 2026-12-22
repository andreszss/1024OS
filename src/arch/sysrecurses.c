#include <arch/cpu.h>
#include <arch/sysrecurses.h>

int term_x = 0;
int term_y = 0;
int shift_pressed = 0;
unsigned char *video_memory = (unsigned char *)0xB8000;

int check_keystatus(void) {
    return inb(0x64) & 0x01;
}
