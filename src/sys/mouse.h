#ifndef MOUSE_H
#define MOUSE_H

void mouse_init(void);
void mouse_irq_handler(void) asm("mouse_irq_handler");
void mouse_get_state(int *x, int *y, unsigned char *buttons);

#endif
