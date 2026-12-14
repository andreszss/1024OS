#ifndef SERIAL_H
#define SERIAL_H

#define SERIAL_COM1 0x3F8

void serial_initialize(void);
void serial_write_char(char character);
void serial_write_string(const char *text);
void serial_write_hex(unsigned int value);
void klog_write(const char *text);
void klog_dump(void);

#endif
