#ifndef SYSRECURSES_H
#define SYSRECURSES_H

extern int term_x;
extern int term_y;
extern int shift_pressed;
extern unsigned char* video_memory;

int check_keystatus(void);

#endif
