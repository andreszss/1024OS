#include <sys/tetris.h>
#include <sys/fb.h>
#include <sys/functions.h>
#include <sys/hardware.h>
#include <sys/interrupts.h>
#include <sys/keyboard.h>
#include <sys/vga.h>

#define TETRIS_WIDTH 10
#define TETRIS_HEIGHT 20
#define TETRIS_CELL 8
#define TETRIS_BOARD_X 108
#define TETRIS_BOARD_Y 20
#define TETRIS_DROP_TICKS 45

static const unsigned char pieces[7][4][4] = {
    {{0, 0, 15, 0}, {2, 2, 2, 2}, {0, 15, 0, 0}, {4, 4, 4, 4}},
    {{6, 6, 0, 0}, {6, 6, 0, 0}, {6, 6, 0, 0}, {6, 6, 0, 0}},
    {{2, 7, 0, 0}, {2, 6, 2, 0}, {0, 7, 2, 0}, {2, 3, 2, 0}},
    {{0, 6, 3, 0}, {1, 3, 2, 0}, {0, 6, 3, 0}, {1, 3, 2, 0}},
    {{0, 3, 6, 0}, {2, 3, 1, 0}, {0, 3, 6, 0}, {2, 3, 1, 0}},
    {{1, 1, 3, 0}, {4, 7, 0, 0}, {3, 2, 2, 0}, {0, 7, 1, 0}},
    {{2, 2, 3, 0}, {0, 7, 4, 0}, {3, 1, 1, 0}, {1, 7, 0, 0}}
};

static const unsigned char piece_colors[7] = {11, 14, 13, 10, 12, 9, 6};
static unsigned char board[TETRIS_HEIGHT][TETRIS_WIDTH];
static int current_piece;
static int current_rotation;
static int current_x;
static int current_y;
static int lines_cleared;
static int score;
static unsigned int random_state;
static int game_over;
static int paused;

static unsigned int tetris_random(void) {
    random_state = random_state * 1664525u + 1013904223u;
    return random_state;
}

static int piece_fits(int piece, int rotation, int x, int y) {
    for (int row = 0; row < 4; row++) {
        unsigned char mask = pieces[piece][rotation][row];
        for (int col = 0; col < 4; col++) {
            if (!(mask & (1u << col))) continue;
            int board_x = x + col;
            int board_y = y + row;
            if (board_x < 0 || board_x >= TETRIS_WIDTH ||
                board_y >= TETRIS_HEIGHT) return 0;
            if (board_y >= 0 && board[board_y][board_x]) return 0;
        }
    }
    return 1;
}

static void draw_cell(int x, int y, unsigned char color) {
    int px = TETRIS_BOARD_X + x * TETRIS_CELL;
    int py = TETRIS_BOARD_Y + y * TETRIS_CELL;
    if (!color) {
        vga_fill_rect(px, py, TETRIS_CELL, TETRIS_CELL, 0);
        return;
    }
    vga_fill_rect(px, py, TETRIS_CELL, TETRIS_CELL, color);
    vga_fill_rect(px, py, TETRIS_CELL, 1, 15);
    vga_fill_rect(px, py, 1, TETRIS_CELL, 15);
    vga_fill_rect(px + TETRIS_CELL - 1, py, 1, TETRIS_CELL, 8);
    vga_fill_rect(px, py + TETRIS_CELL - 1, TETRIS_CELL, 1, 8);
}

static void draw_piece(int piece, int rotation, int x, int y,
                       unsigned char color) {
    for (int row = 0; row < 4; row++) {
        unsigned char mask = pieces[piece][rotation][row];
        for (int col = 0; col < 4; col++) {
            if ((mask & (1u << col)) && y + row >= 0) {
                draw_cell(x + col, y + row, color);
            }
        }
    }
}

static void draw_board(void) {
    for (int y = 0; y < TETRIS_HEIGHT; y++) {
        for (int x = 0; x < TETRIS_WIDTH; x++) {
            draw_cell(x, y, board[y][x] ? piece_colors[board[y][x] - 1] : 0);
        }
    }
    draw_piece(current_piece, current_rotation, current_x, current_y,
               piece_colors[current_piece]);
}

static void draw_static_screen(void) {
    vga_fill_rect(0, 0, VGA_WIDTH, VGA_HEIGHT, 0);
    vga_fill_rect(TETRIS_BOARD_X - 2, TETRIS_BOARD_Y - 2,
                  TETRIS_WIDTH * TETRIS_CELL + 4,
                  TETRIS_HEIGHT * TETRIS_CELL + 4, 8);
    vga_fill_rect(TETRIS_BOARD_X, TETRIS_BOARD_Y,
                  TETRIS_WIDTH * TETRIS_CELL,
                  TETRIS_HEIGHT * TETRIS_CELL, 0);
    vga_draw_string(12, 12, "TETRIS", 14);
    vga_draw_string(198, 24, "SCORE", 11);
    vga_draw_string(198, 64, "LINES", 11);
    vga_draw_string(198, 112, "ARROWS: MOVE", 7);
    vga_draw_string(198, 128, "UP: ROTATE", 7);
    vga_draw_string(198, 144, "DOWN: SOFT DROP", 7);
    vga_draw_string(198, 160, "SPACE: DROP", 7);
    vga_draw_string(198, 176, "P: PAUSE", 7);
    vga_draw_string(12, 176, "Q/ESC: EXIT", 7);
}

static void draw_status(void) {
    char number[12];
    vga_fill_rect(196, 40, 120, 16, 0);
    itoa(score, number);
    vga_draw_string(198, 40, number, 15);
    vga_fill_rect(196, 80, 120, 16, 0);
    itoa(lines_cleared, number);
    vga_draw_string(198, 80, number, 15);
    draw_board();
    if (game_over) {
        vga_fill_rect(TETRIS_BOARD_X + 1, TETRIS_BOARD_Y + 64,
                      TETRIS_WIDTH * TETRIS_CELL - 2, 36, 4);
        vga_draw_string(TETRIS_BOARD_X + 4, TETRIS_BOARD_Y + 68,
                        "GAME OVER", 15);
        vga_draw_string(TETRIS_BOARD_X + 12, TETRIS_BOARD_Y + 84,
                        "Q / ESC", 15);
    } else if (paused) {
        vga_fill_rect(TETRIS_BOARD_X + 1, TETRIS_BOARD_Y + 72,
                      TETRIS_WIDTH * TETRIS_CELL - 2, 20, 8);
        vga_draw_string(TETRIS_BOARD_X + 16, TETRIS_BOARD_Y + 74,
                        "PAUSED", 14);
    }
}

static void spawn_piece(void) {
    current_piece = (int)(tetris_random() % 7);
    current_rotation = 0;
    current_x = 3;
    current_y = 0;
    if (!piece_fits(current_piece, current_rotation, current_x, current_y)) {
        game_over = 1;
    }
}

static void lock_piece(void) {
    for (int row = 0; row < 4; row++) {
        unsigned char mask = pieces[current_piece][current_rotation][row];
        for (int col = 0; col < 4; col++) {
            if (!(mask & (1u << col))) continue;
            int x = current_x + col;
            int y = current_y + row;
            if (y >= 0 && y < TETRIS_HEIGHT && x >= 0 && x < TETRIS_WIDTH) {
                board[y][x] = (unsigned char)(current_piece + 1);
            } else if (y < 0) {
                game_over = 1;
            }
        }
    }

    int cleared = 0;
    for (int y = TETRIS_HEIGHT - 1; y >= 0; y--) {
        int full = 1;
        for (int x = 0; x < TETRIS_WIDTH; x++) {
            if (!board[y][x]) {
                full = 0;
                break;
            }
        }
        if (!full) continue;
        cleared++;
        for (int row = y; row > 0; row--) {
            for (int x = 0; x < TETRIS_WIDTH; x++) {
                board[row][x] = board[row - 1][x];
            }
        }
        for (int x = 0; x < TETRIS_WIDTH; x++) board[0][x] = 0;
        y++;
    }

    if (cleared) {
        static const int line_scores[] = {0, 100, 300, 500, 800};
        score += line_scores[cleared] * (1 + lines_cleared / 10);
        lines_cleared += cleared;
    }
    if (!game_over) spawn_piece();
}

static void drop_piece(void) {
    if (piece_fits(current_piece, current_rotation, current_x, current_y + 1)) {
        current_y++;
        score++;
    } else {
        lock_piece();
    }
}

static void hard_drop_piece(void) {
    int distance = 0;
    while (piece_fits(current_piece, current_rotation,
                      current_x, current_y + 1)) {
        current_y++;
        distance++;
    }
    score += distance * 2;
    lock_piece();
}

int tetris_run(void) {
    if (fb_is_active()) {
        print("tetris: modo VGA legacy no disponible en UEFI (GOP activo).\n", 0x0E);
        return 1;
    }

    for (int y = 0; y < TETRIS_HEIGHT; y++) {
        for (int x = 0; x < TETRIS_WIDTH; x++) board[y][x] = 0;
    }
    score = 0;
    lines_cleared = 0;
    game_over = 0;
    paused = 0;
    random_state = pit_get_ticks() ^ 0x1024u;
    spawn_piece();

    vga_enter_mode13h();
    draw_static_screen();
    draw_status();
    unsigned int last_drop = pit_get_ticks();
    int extended = 0;
    int running = 1;
    while (running) {
        int changed = 0;
        unsigned char scancode;
        while (keyboard_queue_pop(&scancode)) {
            if (scancode == 0xE0) {
                extended = 1;
                continue;
            }
            if (scancode & 0x80) {
                extended = 0;
                continue;
            }
            if (game_over) {
                if (scancode == 0x10 || scancode == 0x01) running = 0;
                continue;
            }
            if (scancode == 0x10 || scancode == 0x01) {
                running = 0;
            } else if (!extended && scancode == 0x19) {
                paused = !paused;
                last_drop = pit_get_ticks();
                changed = 1;
            } else if (paused) {
                extended = 0;
                continue;
            } else if (!extended && scancode == 0x39) {
                hard_drop_piece();
                changed = 1;
            } else if (extended && scancode == 0x4B &&
                       piece_fits(current_piece, current_rotation,
                                  current_x - 1, current_y)) {
                current_x--;
                changed = 1;
            } else if (extended && scancode == 0x4D &&
                       piece_fits(current_piece, current_rotation,
                                  current_x + 1, current_y)) {
                current_x++;
                changed = 1;
            } else if (extended && scancode == 0x50) {
                drop_piece();
                last_drop = pit_get_ticks();
                changed = 1;
            } else if (extended && scancode == 0x48) {
                int rotation = (current_rotation + 1) & 3;
                if (piece_fits(current_piece, rotation, current_x, current_y)) {
                    current_rotation = rotation;
                    changed = 1;
                }
            }
            extended = 0;
        }

        unsigned int ticks = pit_get_ticks();
        unsigned int interval = TETRIS_DROP_TICKS;
        if (lines_cleared >= 20) interval = 8;
        else if (lines_cleared >= 10) interval = 15;
        else if (lines_cleared >= 5) interval = 25;
        if (!paused && !game_over && ticks - last_drop >= interval) {
            drop_piece();
            last_drop = ticks;
            changed = 1;
        }
        if (changed) draw_status();
        if (running) pit_sleep_ms(10);
    }

    vga_exit_to_text();
    return 0;
}
