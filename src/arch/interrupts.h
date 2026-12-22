#ifndef INTERRUPTS_H
#define INTERRUPTS_H

void interrupts_initialize(void);
unsigned int pit_get_ticks(void);
void pit_sleep_ms(unsigned int milliseconds);

#endif
