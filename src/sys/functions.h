#ifndef FUNCTIONS_H
#define FUNCTIONS_H

#include <stddef.h>

extern char command_buffer[80];
extern int buffer_idx;

void beep(int duracion_ms);
void clear_screen(void);
int strcmp(const char *s1, const char *s2);
int strncmp(const char *s1, const char *s2, int n);
void put_char(char c, unsigned char color);
void print(const char *str, unsigned char color);
void print_set_capture(char *buf, unsigned int capacity, unsigned int *out_len);
void halt(void);
void strcpy(char *dest, const char *src);
void trim(char *str);
void *memset(void *destination, int value, size_t count);

#endif
