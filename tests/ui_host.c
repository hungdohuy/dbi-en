/* Run ui/ui.c on a PC. ui_host ASSETS shot GRID OUT.rgbx [GRID ...]: draw recorded screens
   ui_host ASSETS touch GRID X Y: where a touch goes
   ui_host ASSETS server OUT.rgbx GRID GRID...: DBI writes the first screen, then shows the others
   ui_host ASSETS fuzz COUNT: random screens, pictures and touches; meant for -fsanitize=address,undefined */
#define UI_HOST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../ui/ui.c"

/* in assembly, or the compiler takes the constant data for zeros */
__asm__(".data; .balign 16; .globl ui_assets; ui_assets: .zero 2097152; .text");
static u8 font[65536 * 32];
static u32 rnd(u32 n) { static u32 s = 12345; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return n ? s % n : 0; }

int main(int argc, char **argv) {
    u32 *fb = malloc(SW * SH * 4);
    FILE *f = fopen(argv[1], "rb");
    if (argc < 4 || !f || !fread((u8 *)ui_assets, 1, 2 << 20, f)) return 2;
    if (!strcmp(argv[2], "shot")) {
        for (int i = 3; i < argc; i += i == 3 ? 2 : 1) {
            Cell g[COLS * 45]; f = fopen(argv[i], "rb");
            int rows = fread(g, sizeof(Cell) * COLS, 45, f);
            ui_draw(g, COLS, rows, fb, SW, font);
        }
        f = fopen(argv[4], "wb"); fwrite(fb, 4, SW * SH, f); fclose(f);
        return 0;
    }
    if (!strcmp(argv[2], "touch")) {
        Cell g[COLS * 45]; f = fopen(argv[3], "rb");
        u32 x = atoi(argv[4]), y = atoi(argv[5]);
        ui_draw(g, COLS, fread(g, sizeof(Cell) * COLS, 45, f), fb, SW, font); ui_map(&x, &y);
        printf("%u %u\n", x / 16, y / 16);
        return 0;
    }
    if (!strcmp(argv[2], "server")) {
        static u64 con[100];
        for (int i = 4; i < argc; i++) {
            Cell g[COLS * 45]; f = fopen(argv[i], "rb");
            int rows = fread(g, sizeof(Cell) * COLS, 45, f); fclose(f);
            *(int *)((u8 *)con + 0x1c4) = COLS; *(int *)((u8 *)con + 0x1c8) = rows; con[0x1d8 / 8] = (u64)g;
            if (i == 4) for (int y = 0; y < rows; y++) for (int x = 0; x < COLS; x++) ui_cell(con, x, y);
            else ui_draw(g, COLS, rows, fb, SW, font);
        }
        f = fopen(argv[3], "wb"); fwrite(fb, 4, SW * SH, f); fclose(f);
        printf("%s\n", S.url);
        return 0;
    }
    static const u32 chars[] = {'A', '.', '[', ']', '|', '<', '>', ' ', ' ', ' ', ':', '=', '-', '(', ')', '+', '7', 0, 0x2500, 0x2502, 0x250c, 0x2510, 0x2514, 0x2518, 0x251c, 0x2524,
        0x2550, 0x2551, 0x2554, 0x2557, 0x255a, 0x255d, 0x2560, 0x2563, 0x2588, 0x2590, 0x25b2, 0x25ae, 0x25bc, 0xe000, 0x3042, 0x416, 0xffff, 0x1f600, 0xffffffff};
    static const u32 colours[] = {0x800000, 0x6b680d, 0xffffff, 0, 0xc0c0c0, 0x0000ff, 0xffff00, 0x123456};
    for (int n = atoi(argv[3]); n > 0; n--) {
        int rows = rnd(4) ? 36 : 20 + rnd(26), density = 1 + rnd(12);
        Cell *g = malloc(sizeof(Cell) * COLS * rows);                                  /* its own block, so reads past the end are found */
        for (int i = 0; i < COLS * rows; i++) g[i] = (Cell){rnd(density) ? ' ' : chars[rnd(sizeof chars / 4)], colours[rnd(8)], colours[rnd(20) ? 0 : rnd(8)], rnd(512)};
        if (rnd(5)) for (int c = 0; c < COLS; c++) g[4 * COLS + c].ch = 0x2500, g[(rows - 4) * COLS + c].ch = rnd(3) ? 0x2500 : ' ';
        for (int k = rnd(5); k > 0; k--) {                                            /* boxes, also ones that touch the edge */
            int x0 = rnd(COLS - 4), y0 = rnd(rows - 3), x1 = min(COLS - 1, x0 + 3 + rnd(60)), y1 = min(rows - 1, y0 + 2 + rnd(30)), d = rnd(2); u32 bg = colours[rnd(8)];
            for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
                Cell *c = &g[y * COLS + x]; c->bg = bg;
                if (x == x0 || x == x1) c->ch = d ? 0x2551 : 0x2502;
                if (y == y0 || y == y1) c->ch = x == x0 ? (y == y0 ? (d ? 0x2554 : 0x250c) : d ? 0x255a : 0x2514) : x == x1 ? (y == y0 ? (d ? 0x2557 : 0x2510) : d ? 0x255d : 0x2518) : d ? 0x2550 : 0x2500;
            }
        }
        if (!rnd(4)) {                                                                 /* something like a QR code, now and then a real one */
            int n = 21 + 4 * rnd(3), r = rnd(rows), c = rnd(COLS);
            for (int y = 0; y < n && r + y < rows; y++) for (int x = 0; x < n && c + x < COLS; x++) {
                int i = min(x, n - 1 - x), j = min(y, n - 1 - y), corner = i < 8 && j < 8 && !(x > n / 2 && y > n / 2), ring = min(min(i, j), 6 - max(i, j));
                g[(r + y) * COLS + c + x].ch = (corner ? ring >= 0 && ring != 1 : rnd(2)) ? 0x2588 : ' ';
            }
            strcpy(S.url, rnd(2) ? "ftp://255.255.255.255:65535/" : "http://1.2.3.4:5/");
        }
        for (int k = rnd(3); k > 0; k--) {
            int w = 1 + rnd(300), h = 1 + rnd(300); u8 *p = calloc(w * h, 3);
            ui_image(0, (int)rnd(1400) - 60, (int)rnd(800) - 40, w, h, p); free(p);
            ui_fill(0, rnd(1300), rnd(740), rnd(200), rnd(200), rnd(0));
        }
        ui_draw(g, COLS, rows, fb, SW, font);
        for (int k = 0; k < 40; k++) {
            u32 x = rnd(1400), y = rnd(800); ui_map(&x, &y);
            if (x >= SW || y >= (u32)rows * 16) { printf("touch outside: %u %u\n", x, y); return 1; }
            ui_cell(0, rnd(300), rnd(300));
        }
        if (!rnd(6)) for (int y = 0; y < rows; y++) for (int x = 0; x < COLS; x++) ui_cell(0, x, y);
        if (S.nimg < 0) { printf("pictures: %d\n", S.nimg); return 1; }
        free(g);
    }
    puts("ok");
    return 0;
}
