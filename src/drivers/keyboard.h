#ifndef KEYBOARD_H
#define KEYBOARD_H

#define KEYBOARD_QUEUE_SIZE 64

void keyboard_queue_initialize(void);
void keyboard_queue_push(unsigned char scancode);
int keyboard_queue_pop(unsigned char *scancode);
int keyboard_queue_has_data(void);
char get_ascii(unsigned char sc, int shift);
int keyboard_set_layout(const char *layout);
const char *keyboard_get_layout(void);

#endif
