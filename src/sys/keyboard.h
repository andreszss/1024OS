#ifndef KEYBOARD_H
#define KEYBOARD_H

#define KEYBOARD_QUEUE_SIZE 64

static unsigned char keyboard_scancode_queue[KEYBOARD_QUEUE_SIZE];
static volatile unsigned int keyboard_queue_head;
static volatile unsigned int keyboard_queue_tail;

void keyboard_queue_initialize(void) {
    keyboard_queue_head = 0;
    keyboard_queue_tail = 0;
}

void keyboard_queue_push(unsigned char scancode) {
    unsigned int next = (keyboard_queue_head + 1) & (KEYBOARD_QUEUE_SIZE - 1);
    if (next == keyboard_queue_tail) return;
    keyboard_scancode_queue[keyboard_queue_head] = scancode;
    keyboard_queue_head = next;
}

int keyboard_queue_pop(unsigned char *scancode) {
    if (keyboard_queue_tail == keyboard_queue_head) return 0;
    *scancode = keyboard_scancode_queue[keyboard_queue_tail];
    keyboard_queue_tail = (keyboard_queue_tail + 1) & (KEYBOARD_QUEUE_SIZE - 1);
    return 1;
}

int keyboard_queue_has_data(void) {
    return keyboard_queue_tail != keyboard_queue_head;
}

char get_ascii(unsigned char sc, int shift) {
    static char map_normal[128] = {
        0, 0, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', 0, 0,
        'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', 0, 0, 0, 0,
        'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', 0, 0, 0, 0, 0,
        'z', 'x', 'c', 'v', 'b', 'n', 'm',
        [0x27] = ';', [0x34] = '.', [0x35] = '/'
    };
    
    static char map_shift[128] = {
        0, 0, '!', '"', '#', '$', '%', '&', '/', '(', ')', '=', '_', '+', 0, 0,
        'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', 0, 0, 0, 0,
        'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', 0, 0, 0, 0, 0,
        'Z', 'X', 'C', 'V', 'B', 'N', 'M',
        [0x27] = ':', [0x34] = '>', [0x35] = '?'
    };

    if (sc == 0x39) return ' ';
    if (sc < 128) {
        return shift ? map_shift[sc] : map_normal[sc];
    }
    return 0;
}

#endif