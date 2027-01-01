/* A new front end for DBI.
 *
 * DBI draws its screens as a grid of text cells, 80 wide. This code takes over the
 * last step: it reads the finished grid, works out what it shows (header, list,
 * selected row, switches, dialogs, button hints) and draws that as a modern page.
 * What DBI does, and what it writes into the grid, stays the same.
 *
 * It has no libraries and no relocations: tools/build_ui.py links it to a fixed
 * place in the DBI file. The same file builds on a PC for previews (UI_HOST).
 */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long u64;
typedef signed char i8; typedef short i16;
enum { SW = 1280, SH = 720, COLS = 80, MAXROWS = 45, DEPTH = 4 };

typedef struct { u32 ch, fg, bg, flags; } Cell;
typedef struct { u32 off; u16 adv; i8 x, y; u8 w, h; u16 pad; } Glyph;                 /* adv in 1/64 px */
typedef struct { u16 size, base; u32 glyphs; } Face;
typedef struct {
    u32 bg, panel, card, line, text, muted, accent, on_accent, select, select_text, red, yellow, green, cyan, blue, magenta;
} Theme;
typedef struct { char magic[4]; u32 index, bits, faces; Face face[8]; Theme theme; char name[32]; u32 named, nnamed; } Assets;   /* named: {hash of a menu text, icon} */
enum { F15, F18, F21, F28, F15B, F18B, F21B, F28B };

extern const u8 ui_assets[];
#define A ((const Assets *)ui_assets)
#define T (A->theme)
#define INDEX ((const u16 *)(ui_assets + A->index))

void *memset(void *d, int c, u64 n) { u8 *p = d; while (n--) *p++ = c; return d; }
void *memcpy(void *d, const void *s, u64 n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
static int min(int a, int b) { return a < b ? a : b; }
static int max(int a, int b) { return a > b ? a : b; }
static int abs_(int a) { return a < 0 ? -a : a; }

/* ---- state ------------------------------------------------------------------ */
typedef struct { i16 x, y, w, h; } Rect;
typedef struct { i16 x0, y0, x1, y1; } Box;                                            /* cells, borders included */
typedef struct { Rect r; i16 row, col; int cw; } Hit;                                  /* cw: pixels per column * 256 */
typedef struct { i16 a, b; u8 kind, right, center; u32 bg; } Seg;
enum { TEXT, PILL, BAR };
typedef struct { i16 n; u8 type, sel; i16 y, h; u32 bg; Seg s[14]; } Row;
enum { BLANK, RULE, HEAD, LINE, TABTOP, TABS, TABEND };

static struct {
    u64 magic;
    u32 *fb; int stride, rows; const u8 *font;                                          /* DBI's own 1-bit font */
    int depth, nhit, nimg, rotate; Rect pic; Cell page[COLS * MAXROWS];
    Cell grid[DEPTH][MAXROWS * COLS]; Box box[DEPTH];
    Hit hit[MAXROWS * 4];
    Row row[MAXROWS];
    u8 imgcell[MAXROWS + 1][COLS];
    char word[64], url[64]; int nword, lastx, lasty;                                    /* the word that DBI writes now, and its last web address */
    Cell title[COLS]; int server, codec, coden;                                         /* title and QR code of the page of DBI's server */
    u32 image[SW * SH];
} S;
#define MAGIC 0x3169754943524544ul

/* ---- pixels ------------------------------------------------------------------ */
static u32 mix(u32 d, u32 s, u32 a) {                                                   /* a: 0..256 */
    u32 rb = d & 0xff00ff, g = d & 0xff00;
    rb += (((s & 0xff00ff) - rb) * a) >> 8; g += (((s & 0xff00) - g) * a) >> 8;
    return (rb & 0xff00ff) | (g & 0xff00);
}
static void put(int x, int y, u32 c, u32 a) {
    if ((unsigned)x < SW && (unsigned)y < SH) { u32 *p = S.fb + y * S.stride + x; *p = mix(*p, c, a); }
}
static void fill(int x, int y, int w, int h, u32 c, u32 a) {
    if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; }
    w = min(w, SW - x); h = min(h, SH - y);
    for (int j = 0; j < h; j++) {
        u32 *p = S.fb + (y + j) * S.stride + x;
        if (a >= 256) for (int i = 0; i < w; i++) p[i] = c;
        else for (int i = 0; i < w; i++) p[i] = mix(p[i], c, a);
    }
}
/* how much of the pixel (dx, dy) from a corner circle's centre is covered, 0..256 */
static int corner(int dx, int dy, int r) {
    int n = 0;
    for (int j = 1; j < 8; j += 2) for (int i = 1; i < 8; i += 2) {
        int x = dx * 8 + i, y = dy * 8 + j;
        n += x * x + y * y <= r * r * 64;
    }
    return n * 16;
}
static void rounded(int x, int y, int w, int h, int r, u32 c, u32 a) {
    if (w <= 0 || h <= 0) return;
    r = min(r, min(w, h) / 2);
    fill(x, y + r, w, h - 2 * r, c, a); fill(x + r, y, w - 2 * r, r, c, a); fill(x + r, y + h - r, w - 2 * r, r, c, a);
    for (int j = 0; j < r; j++) for (int i = 0; i < r; i++) {
        u32 k = corner(i, j, r) * a >> 8;
        if (!k) continue;
        put(x + r - 1 - i, y + r - 1 - j, c, k); put(x + w - r + i, y + r - 1 - j, c, k);
        put(x + r - 1 - i, y + h - r + j, c, k); put(x + w - r + i, y + h - r + j, c, k);
    }
}
static void outline(int x, int y, int w, int h, int r, int t, u32 c, u32 inner) {
    rounded(x, y, w, h, r, c, 256); rounded(x + t, y + t, w - 2 * t, h - 2 * t, r - t, inner, 256);
}

/* ---- text -------------------------------------------------------------------- */
static const Glyph *glyph(int f, u32 c) {
    int i = c < 0x2700 ? INDEX[c] : 0;
    return i ? (const Glyph *)(ui_assets + A->face[f].glyphs) + i : 0;
}
static int advance(int f, u32 c) { const Glyph *g = glyph(f, c); return g ? g->adv : 17 * 64; }
static int draw_glyph(int x64, int y, int f, u32 c, u32 color, int x1) {                /* y: top of the line box */
    const Glyph *g = glyph(f, c); int x = (x64 + 32) >> 6;
    if (g) {
        const u8 *b = ui_assets + A->bits + g->off; int i = 0;
        for (int v = 0; v < g->h; v++) for (int u = 0; u < g->w; u++, i++) {
            u32 a = b[i >> 1] >> (i & 1 ? 4 : 0) & 15;
            if (a && x + g->x + u < x1) put(x + g->x + u, y + g->y + v, color, a * 273 >> 4);
        }
        return g->adv;
    }
    if (c > 32 && c < 0x10000 && S.font) {                                              /* e.g. Japanese, button icons */
        const u16 *b = (const u16 *)(S.font + c * 32);
        y += A->face[f].base - 14;
        for (int v = 0; v < 16; v++) for (int u = 0; u < 16; u++)
            if (b[v] >> (15 - u) & 1 && x + u < x1) put(x + u, y + v, color, 230);
    }
    return 17 * 64;
}
static int line_height(int f) { return A->face[f].size * 5 / 4; }

static u32 colour(u32 c) {                                                              /* DBI's colours: 0x00BBGGRR */
    int r = c & 255, g = c >> 8 & 255, b = c >> 16 & 255, hi = max(r, max(g, b)), lo = min(r, min(g, b));
    if (hi - lo < 40) return hi < 170 && hi > 60 ? T.muted : T.text;
    if (r == hi) return b > 100 && b > g + 40 ? T.magenta : g > 110 ? T.yellow : T.red;
    if (g == hi) return b > 100 ? T.cyan : T.green;
    return g > 110 ? T.cyan : r > 100 ? T.magenta : T.blue;
}
static int light(u32 c) { return (c & 255) * 3 + (c >> 8 & 255) * 6 + (c >> 16 & 255) > 1300; }

static int cells_width(const Cell *c, int n, int f) { int w = 0; for (int i = 0; i < n; i++) w += advance(f, c[i].ch); return (w + 63) >> 6; }
static int smaller(int f) { return f == F15 || f == F15B ? -1 : f - 1; }
/* fixed: one colour for all, or 0xffffffff to follow DBI's colours. Returns the end. */
static int draw_cells(const Cell *c, int n, int x, int yc, int f, int room, u32 fixed) {
    while (cells_width(c, n, f) > room && smaller(f) >= 0) f = smaller(f);
    int w = cells_width(c, n, f), squeeze = w > room ? max(60, room * 100 / w) : 100, p = x * 64, y = yc - line_height(f) / 2;
    for (int i = 0; i < n; i++) {
        u32 k = fixed != 0xffffffff ? fixed : colour(light(c[i].bg) ? 0 : c[i].fg);
        int a = advance(f, c[i].ch) * squeeze / 100;
        draw_glyph(p, y, f, c[i].ch, k, x + room);
        if (c[i].flags & 0x108) fill(p >> 6, c[i].flags & 8 ? y + line_height(f) - 2 : yc, (a + 63) >> 6, 1, k, 200);
        p += a;
    }
    return (p + 63) >> 6;
}
static int text_width(const char *s, int f) { int w = 0; for (; *s; s++) w += advance(f, (u8)*s); return (w + 63) >> 6; }
static int draw_text(const char *s, int x, int yc, int f, u32 c) {
    int p = x * 64, y = yc - line_height(f) / 2;
    for (; *s; s++) p += draw_glyph(p, y, f, (u8)*s, c, SW);
    return (p + 63) >> 6;
}

enum { FOLDER = 0x2600, UP, PACKAGE, APP, TEXTFILE, ARCHIVE, IMAGE, BOOK, MUSIC, ANYFILE, CHECKED };
static void draw_icon(u32 icon, int x, int yc, int f, u32 c) { draw_glyph(x * 64, yc - line_height(f) / 2, f, icon, c, SW); }
static u32 menu_icon(const Cell *c, int n) {
    const u32 *t = (const u32 *)(ui_assets + A->named); u32 h = 0x811c9dc5;
    for (int i = 0; i < n; i++) h = (h ^ c[i].ch) * 0x01000193;
    for (u32 i = 0; i < A->nnamed; i++) if (t[2 * i] == h) return t[2 * i + 1];
    return 0;
}
static u32 file_icon(const Cell *c, int n) {
    static const struct { char ext[5]; u16 icon; } T2[] = {{"nsp", PACKAGE}, {"nsz", PACKAGE}, {"xci", PACKAGE}, {"xcz", PACKAGE}, {"nro", APP}, {"txt", TEXTFILE}, {"log", TEXTFILE}, {"ini", TEXTFILE},
        {"md", TEXTFILE}, {"json", TEXTFILE}, {"keys", TEXTFILE}, {"zip", ARCHIVE}, {"7z", ARCHIVE}, {"rar", ARCHIVE}, {"png", IMAGE}, {"jpg", IMAGE}, {"jpeg", IMAGE}, {"mp4", IMAGE},
        {"fb2", BOOK}, {"epub", BOOK}, {"cbz", BOOK}, {"cbr", BOOK}, {"pdf", BOOK}, {"mp3", MUSIC}};
    int d = n; while (d > 0 && c[d - 1].ch != '.') d--;
    for (u32 i = 0; d && i < sizeof T2 / sizeof *T2; i++) {
        int k = 0; while (k < n - d && k < 4 && (c[d + k].ch | 32) == (u32)(u8)T2[i].ext[k]) k++;
        if (k == n - d && (k == 4 || !T2[i].ext[k])) return T2[i].icon;
    }
    return ANYFILE;
}

/* ---- reading the grid -------------------------------------------------------- */
static int is_line(u32 c) { return c >= 0x2500 && c < 0x2580; }
static int is_block(u32 c) { return c >= 0x2588 && c < 0x2594; }
static int is_blank(u32 c) { return c <= 32 || c == 0xa0 || is_line(c); }
static int is_side(u32 c) { return is_line(c) || c == 0x25b2 || c == 0x25bc || c == 0x25ae || c == 0x2588; }

static void hit(int x, int y, int w, int h, int row, int col, int cw) {
    if (S.nhit < MAXROWS * 4) S.hit[S.nhit++] = (Hit){{x, y, w, h}, row, col, cw};
}

static int find_box(const Cell *g, int x, int y, int bottom, Box *out) {
    u32 c = g[y * COLS + x].ch;
    if (c != 0x250c && c != 0x2554) return 0;
    for (int x1 = x + 3, words = 0; x1 < COLS - 1; x1++) {
        u32 t = g[y * COLS + x1].ch;
        if (t == 0x2510 || t == 0x2557) {
            for (int y1 = y + 1; y1 <= bottom; y1++) {
                u32 l = g[y1 * COLS + x].ch, r = g[y1 * COLS + x1].ch;
                if ((l == 0x2514 || l == 0x255a) && (r == 0x2518 || r == 0x255d)) {
                    if (y1 - y < 2) return 0;
                    *out = (Box){x, y, x1, y1};
                    return 1;
                }
                if (!is_side(l) || !is_side(r)) return 0;
            }
            return 0;
        }
        if (t == 0x250c || t == 0x2554 || (!is_line(t) && ++words > 40)) return 0;
    }
    return 0;
}

static u32 common_bg(const Cell *g, int r0, int r1, int c0, int c1) {
    u32 best = g[r0 * COLS + c0].bg; int n = 0;                                          /* majority vote */
    for (int r = r0; r < r1; r++) for (int c = c0; c < c1; c++) {
        u32 b = g[r * COLS + c].bg;
        if (b == best) n++; else if (--n < 0) best = b, n = 1;
    }
    return best;
}

static void add_seg(Row *r, int a, int b, int kind, u32 bg) {
    if (r->n < 14) r->s[r->n++] = (Seg){a, b, kind, 0, 0, bg};
}

static int is_hex(const Cell *c) {                                                      /* a line of the hex view */
    for (int i = 0; i < 8; i++) if (!((c[i].ch >= '0' && c[i].ch <= '9') || (c[i].ch >= 'A' && c[i].ch <= 'F'))) return 0;
    return c[8].ch == ' ';
}

static void read_row(const Cell *g, Row *r, int c0, int c1, u32 bg, int skip, int raw) {
    int seen = 0, rule = 0, other = 0;
    r->n = 0; r->sel = 0; r->type = BLANK; r->bg = bg;
    for (int c = c0; c < c1; c++) seen += g[c].bg != bg && c != skip;
    if (seen * 10 >= (c1 - c0) * 7) { r->sel = 1; r->bg = common_bg(g, 0, 1, c0, c1); }
    for (int c = c0; c < c1; c++) {
        if (c == skip) continue;
        u32 h = g[c].ch;
        if (is_line(h) ? !(h == 0x2502 || h == 0x2551) : h == '=' || h == '-') rule++; else if (h > 32 && !is_line(h)) other++;
    }
    if (rule >= 3 && !other && !raw) { r->type = RULE; return; }
    for (int c = c0; c < c1;) {
        u32 h = g[c].ch;
        if (c == skip) { c++; continue; }
        if (g[c].bg != r->bg) {                                                         /* a switch or a badge */
            int e = c, any = 0; u32 b = g[c].bg;
            while (e < c1 && e != skip && g[e].bg == b) any |= !is_blank(g[e].ch), e++;
            if (any) add_seg(r, c, e, PILL, b);
            c = e; continue;
        }
        if (is_block(h)) {
            int e = c;
            while (e < c1 && is_block(g[e].ch) && g[e].bg == r->bg) e++;
            add_seg(r, c, e, BAR, 0); c = e; continue;
        }
        if (is_blank(h)) { c++; continue; }
        int e = c + 1, gap = 0, last = e;
        for (; e < c1 && e != skip && g[e].bg == r->bg && !is_block(g[e].ch); e++) {
            if (is_line(g[e].ch)) break;
            if (is_blank(g[e].ch)) { if (++gap > 1) break; } else gap = 0, last = e + 1;
            if (!raw && e > c + 1 && g[e].ch == ':' && gap == 0 && g[e - 1].ch == ' ' && e + 1 < c1 && g[e + 1].ch == ' ') { last = e - 1; break; }     /* label : value */
        }
        if (h == '[' && !r->n && !raw && c + 3 < c1 && g[c + 1].ch > 32 && g[c + 2].ch == ']') last = c + 3;            /* "[F]": a favourite */
        /* "[S|bud ] name": the flags in front of a game are a column of their own */
        if (h == '[' && g[c + 2].ch == '|' && !raw)
            for (int k = c + 3; k < c + 12 && k < c1; k++) if (g[k].ch == ']') { last = k + 1; break; }
        if (!raw && last >= c1 - 2 && last - c > 12) {                                   /* a size with only one space in front */
            int u = last, z; while (u > c && g[u - 1].ch > 32) u--;
            z = u - 1; while (z > c && ((g[z - 1].ch >= '0' && g[z - 1].ch <= '9') || g[z - 1].ch == '.')) z--;
            if (last - u < 4 && z < u - 1 && z > c && g[z - 1].ch == ' ') { add_seg(r, c, z - 1, TEXT, 0); c = z; }
        }
        add_seg(r, c, last, TEXT, 0);
        c = last;
    }
    if (r->n) r->type = LINE;
}

/* ---- one block of rows (the page, a panel or a dialog) ----------------------- */
typedef struct {
    int r0, r1, c0, c1;                                                                 /* cells, ends not included */
    Rect at; int cw;                                                                    /* pixels; column width * 256 */
    int hmax, gap;                                                                      /* row height; empty row in % of it */
    int dialog, skip, raw; u32 bg, surface;                                             /* raw: a file as it is */
} Block;
static int X(const Block *b, int c) { return b->at.x + ((c - b->c0) * b->cw >> 8); }

static void read_block(const Cell *g, Block *b) {
    b->skip = -1; b->bg = common_bg(g, b->r0, b->r1, b->c0, b->c1);
    for (int r = b->r0; r < min(b->r0 + 2, b->r1); r++) for (int c = b->c0; c < b->c1; c++)
        if (g[r * COLS + c].ch == 0x25b2 && g[(b->r1 - 1) * COLS + c].ch == 0x25bc) b->skip = c;
    for (int r = b->r0; r < b->r1; r++) read_row(g + r * COLS, &S.row[r], b->c0, b->c1, b->bg, b->skip, b->raw);
    if (b->raw) return;
    for (int r = b->r0; r < b->r1; r++) {
        Row *w = &S.row[r];
        const Cell *l = g + r * COLS;
        if (r + 1 < b->r1 && w->type == LINE && w->n == 1 && S.row[r + 1].type == RULE && (l[COLS + w->s[0].a].ch == '=' || l[COLS + w->s[0].a].ch == '-')) w->type = HEAD;
        if (r + 2 < b->r1 && w->type == RULE && S.row[r + 1].type == LINE && S.row[r + 2].type == RULE)
            for (int c = b->c0; c < b->c1; c++)
                if (l[c].ch == 0x250c && l[2 * COLS + c].ch == 0x2518) { w->type = TABTOP; S.row[r + 1].type = TABS; S.row[r + 2].type = TABEND; }
    }
    /* alignment: compare each piece with the same column in the other rows */
    for (int r = b->r0; r < b->r1; r++) for (int i = 0; i < S.row[r].n; i++) {
        Seg *s = &S.row[r].s[i]; int left = 0, right = 0, over = 0;
        if (s->kind != TEXT || g[r * COLS + s->a].ch == ':') continue;
        for (int q = b->r0; q < b->r1; q++) for (int k = 0; k < S.row[q].n; k++) {
            Seg *t = &S.row[q].s[k];
            if (q == r || t->kind != TEXT) continue;
            if (t->a == s->a && t->b != s->b) left++;
            if (abs_(t->b - s->b) < 2 && t->a != s->a) { right++; over |= t->b > s->b; }
        }
        if (i && (right > left || (s->b >= b->c1 - 2 && !left))) { s->right = 1; s->b += 0; if (over) s->right = 2; }
        if (S.row[r].n == 1 && s->a > b->c0 + 1 && abs_((s->a - b->c0) - (b->c1 - s->b)) < 2 + (s->b - s->a > 60) && !left) s->center = 1;
    }
}

static int spacing(const Block *b, int r, int h, int *next) {                           /* height of the empty rows from r on */
    int n = 0;
    while (r + n < b->r1 && S.row[r + n].type == BLANK) n++;
    *next = r + n;
    return h * b->gap * min(n, 3) / 100;
}
static int row_height(int type, int h) { return type == RULE || type == TABEND ? max(6, h / 4) : type == TABTOP ? 0 : h; }
static int block_height(const Block *b, int h) {
    int y = 0;
    for (int r = b->r0; r < b->r1;) if (S.row[r].type == BLANK) y += spacing(b, r, h, &r); else y += row_height(S.row[r++].type, h);
    return y;
}

static int is_dir(const Cell *c, int n) { return n == 5 && c[0].ch == '<' && c[1].ch == 'D' && c[4].ch == '>'; }

static void draw_block(const Cell *g, Block *b) {
    int h = b->hmax, first = b->r0, y = b->at.y, last = b->r1;
    while (last > b->r0 && S.row[last - 1].type == BLANK) last--;
    int end = b->r1; b->r1 = last;
    while (h > 14 && block_height(b, h) > b->at.h) h--;
    int f = h >= 34 ? F21 : h >= 20 ? F18 : F15, bold = F15B - F15;
    u32 sel = b->dialog ? T.accent : T.select, sel_text = b->dialog ? T.on_accent : T.select_text;
    while (first < last && S.row[first].type == BLANK) first++;
    int files = 0, icons = 0, room = b->dialog ? 40 : 38;                                 /* room: for the icons in front */
    for (int r = first; r < last; r++) if (S.row[r].type == LINE && S.row[r].n) {
        Seg *s = S.row[r].s, *e = s + S.row[r].n - 1;
        files |= e > s && is_dir(g + r * COLS + e->a, e->b - e->a);
        icons |= S.row[r].n == 1 && menu_icon(g + r * COLS + s->a, s->b - s->a);
    }
    if (first - b->r0 > 3) y += b->at.h * (first - b->r0) / (end - b->r0);                /* e.g. "Nothing here" */
    for (int r = first; r < last;) {
        Row *w = &S.row[r]; const Cell *l = g + r * COLS;
        if (w->type == BLANK) {
            int n = r, d = spacing(b, r, h, &r);
            y += d;
            if (r - n > 3) y = max(y, b->at.y + b->at.h * (r - b->r0) / (end - b->r0) - h / 2);
            continue;
        }
        int rh = row_height(w->type, h), yc = y + rh / 2, pills = 0;
        w->y = y; w->h = rh;
        if (rh) hit(b->at.x - 12, y, b->at.w + 24, rh, r, b->c0, b->cw);
        if (w->type == RULE || w->type == TABEND) {
            if (w->type == TABEND || r == b->r0 || S.row[r - 1].type != HEAD) {
                int a = b->c0, e = b->c1 - 1;
                while (a < e && l[a].ch <= 32) a++;
                while (e > a && l[e].ch <= 32) e--;
                fill(X(b, a), yc, X(b, e + 1) - X(b, a), 1, T.line, 256);
            }
        } else if (w->sel) {
            rounded(b->at.x - 14, y + (h > 30), b->at.w + 28, rh - 2 * (h > 30), min(10, rh / 3), sel, 256);
            if (!b->dialog) rounded(b->at.x - 14, y + rh / 4, 4, rh - rh / 2, 2, T.accent, 256);
        }
        for (int i = 0; i < w->n; i++) pills += w->s[i].kind == PILL;
        for (int i = 0; i < w->n; i++) {
            Seg *s = &w->s[i]; const Cell *c = l + s->a; int n = s->b - s->a, face = f + (w->sel || w->type == HEAD ? bold : 0);
            int x = X(b, s->a), stop = i + 1 < w->n && !w->s[i + 1].right ? X(b, w->s[i + 1].a) - 8 : b->at.x + b->at.w;
            u32 fixed = w->type == HEAD ? T.accent : 0xffffffff;
            if (w->sel) { int plain = 1; for (int k = 0; k < n; k++) plain &= colour(light(c[k].bg) ? 0 : c[k].fg) == T.text; if (plain || b->dialog) fixed = sel_text; }
            if (s->kind == BAR) {
                int up = r > b->r0 && is_block(l[s->a - COLS].ch), dn = r + 1 < b->r1 && is_block(l[s->a + COLS].ch), t = up | dn ? rh : max(8, rh * 2 / 5);
                u32 k = c->fg == 0x808080 || (c->fg & 255) < 60 ? T.muted : colour(c->fg) == T.text ? T.accent : colour(c->fg);
                int bw = (n * b->cw >> 8) - (c[n - 1].ch > 0x2588 && c[n - 1].ch < 0x2590 ? (c[n - 1].ch - 0x2588) * b->cw >> 11 : 0);
                rounded(x, yc - t / 2, bw, t, up | dn ? 0 : 5, k, 256);
                continue;
            }
            if (s->kind == PILL) {
                int a = 0, e = n, on = light(s->bg);
                while (a < e && is_blank(c[a].ch)) a++;
                while (e > a && is_blank(c[e - 1].ch)) e--;
                int tw = cells_width(c + a, e - a, face), pw = max(tw + 24, n * b->cw >> 8), ph = min(rh - 2, 30);
                rounded(x, yc - ph / 2, pw, ph, ph / 2, w->sel ? T.accent : on ? T.line : mix(b->surface, colour(s->bg), 90), 256);
                draw_cells(c + a, e - a, x + (pw - tw) / 2, yc, face, pw, w->sel ? T.on_accent : on ? T.text : 0xffffffff);
                continue;
            }
            if (b->raw) {
                if (!is_hex(l + b->c0)) { draw_cells(c, n, x, yc, face, max(20, stop - x), fixed); continue; }
                for (int k = 0; k < n; k++) if (c[k].ch > 32) draw_cells(c + k, 1, X(b, s->a + k), yc, face, 20, s->a + k < b->c0 + 8 ? T.muted : fixed);
                continue;
            }
            if (c->ch == ':' && (n == 1 || (i && c[1].ch == ' '))) { if (n < 3) continue; c += 2; n -= 2; }
            if (n > 1 && c[n - 1].ch == ':' && i + 1 < w->n) while (n > 1 && (c[n - 1].ch == ':' || c[n - 1].ch <= 32)) n--;
            if (c[0].ch == '[' && n > 2 && (c[2].ch == '|' || n == 3) && c[n - 1].ch == ']') {       /* where the game is, and its parts */
                int ph = min(rh - 4, 26), sf = min(f, F18);
                rounded(x, yc - ph / 2, ph + 2, ph, 6, w->sel ? T.accent : T.line, 256);
                int tw = cells_width(c + 1, 1, sf + bold);
                draw_cells(c + 1, 1, x + (ph + 2 - tw) / 2, yc, sf + bold, 40, w->sel ? T.on_accent : T.text);
                for (int k = 3; k < n - 1; k++) if (c[k].ch > 32) draw_cells(c + k, 1, x + ph + 10 + (k - 3) * 13, yc, sf, 40, w->sel ? T.select_text : T.muted);
                continue;
            }
            if (i && is_dir(c, n)) continue;
            if (!i && s->kind == TEXT && w->type == LINE && (files || icons) && !s->center) {
                Seg *e = &w->s[w->n - 1]; u32 k = b->dialog && w->sel ? sel_text : w->sel ? T.accent : T.muted, ic = menu_icon(c, n);
                if (files) {
                    ic = is_dir(l + e->a, e->b - e->a) ? c[0].ch == '.' && n == 2 ? UP : FOLDER : file_icon(c, n);
                    if (ic == FOLDER) k = T.accent;
                    if (colour(c->fg) == T.cyan) ic = CHECKED, k = T.cyan;
                }
                if (ic) draw_icon(ic, x, yc, f, k);
                x += h >= 34 ? room : 32;
            }
            int tw = cells_width(c, n, face);
            if (w->type == TABS) {
                int on = is_line(l[max(s->a, 1) - 1].ch), a = s->a, e = s->b;
                for (int k = s->a; k > b->c0 && l[k].ch != 0x2502; k--) a = k;
                for (int k = s->b; k < b->c1 && l[k].ch != 0x2502; k++) e = k + 1;
                on = g[(r - 1) * COLS + s->a].ch == 0x2500;
                if (on) rounded(X(b, a), y + rh + max(6, h / 4) / 2 - 1, X(b, e) - X(b, a), 3, 1, T.accent, 256);
                draw_cells(c, n, X(b, s->a) + ((n * b->cw >> 8) - tw) / 2, yc, on ? f + bold : f, 400, on ? T.text : T.muted);
                continue;
            }
            if (s->center) x = b->at.x + max(0, (b->at.w - tw) / 2), stop = b->at.x + b->at.w;
            else if (s->right) { int e = min(X(b, s->b + (s->right > 1)), b->at.x + b->at.w); x = max(e - tw, x); stop = e; }
            else if (pills && i && n < 12) x = X(b, s->a) + ((n * b->cw >> 8) - tw) / 2;
            if (pills && i && fixed == 0xffffffff && n < 12) fixed = T.muted;
            draw_cells(c, n, x, yc, face, max(20, stop - x), fixed);
        }
        y += rh; r++;
    }
    b->r1 = end;
    if (b->skip >= 0) {                                                                 /* scroll bar */
        int t0 = -1, t1 = 0, n = b->r1 - b->r0 - 2, x = b->at.x + b->at.w + 18, H = b->at.h;
        for (int r = b->r0 + 1; r < b->r1 - 1; r++) if (g[r * COLS + b->skip].ch > 32 && !is_line(g[r * COLS + b->skip].ch)) { if (t0 < 0) t0 = r - b->r0 - 1; t1 = r - b->r0; }
        rounded(x, b->at.y, 6, H, 3, T.line, 160);
        if (t0 >= 0 && n > 0) rounded(x, b->at.y + (H - 40) * t0 / n, 6, max(40, H * (t1 - t0) / n), 3, T.muted, 256);
    }
}

/* ---- header and footer ------------------------------------------------------- */
static int digits(const Cell *c, int a, int b) { int v = -1; for (; a < b; a++) if (c[a].ch >= '0' && c[a].ch <= '9') v = max(v, 0) * 10 + c[a].ch - '0'; else if (v >= 0) break; return v; }


static int status(const Cell *l, int x) {                                               /* the bottom line, drawn from the right */
    int a = -1, b = -1, e = COLS - 1;
    for (int c = 40; c < COLS - 1; c++) { if (l[c].ch == '[') a = c; if (a >= 0 && b < 0 && (l[c].ch == '}' || l[c].ch == ']')) b = c; }
    if (a < 0 || b < 0) return x;
    while (e > b && is_blank(l[e - 1].ch)) e--;
    int v = min(100, max(0, digits(l, b + 1, e))), i = b + 1;
    while (i < e && is_blank(l[i].ch)) i++;
    x -= cells_width(l + i, e - i, F18); draw_cells(l + i, e - i, x, 28, F18, 100, T.text);
    x -= 36; outline(x, 21, 26, 14, 4, 2, T.muted, T.bg); rounded(x + 26, 25, 3, 6, 1, T.muted, 256);
    rounded(x + 4, 25, max(2, 18 * v / 100), 6, 1, v > 20 ? T.green : T.red, 256);
    for (int c = a - 1; c > 40 && !is_line(l[c].ch); c--) {
        if (l[c].ch <= 32 || l[c].ch == '|') continue;
        x -= 24; draw_glyph(x * 64, 28 - line_height(F18) / 2, F18, l[c].ch, colour(l[c].fg) == T.text ? T.muted : colour(l[c].fg), SW);
    }
    return x - 20;
}

static int key_char(u32 c) { return (c >= '0' && c <= '9') || c == 'A' || c == 'B' || c == 'X' || c == 'Y' || c == 'L' || c == 'R' || c == 'Z' || c == 'S'
    || c == '+' || c == '-' || c == '/' || c == '(' || c == ')' || (c >= 0x2190 && c < 0x2200) || (c >= 0x2b00 && c < 0x2c00) || (c >= 0x27a0 && c < 0x27c0) || (c >= 0xe000 && c < 0xf900); }

static int hints(const Cell *l, int row, int x, int yc, int draw, int f) {              /* "A open, (+) menu" -> buttons */
    int c = 1, e = COLS - 1;
    while (c < e && is_blank(l[c].ch)) c++;
    while (e > c && is_blank(l[e - 1].ch)) e--;
    while (c < e) {
        int n = c, k = c;
        while (n < e && !(l[n].ch == ',' && n + 1 < e && l[n + 1].ch <= 32)) n++;
        while (k < n && key_char(l[k].ch)) k++;
        int x0 = x, from = c, to = n;
        if (k > c && k - c < 7 && (k == n || l[k].ch <= 32 || l[k].ch == ':') && !(l[c].ch >= '0' && l[c].ch <= '9')) {
            int a = c, b = k;
            if (l[a].ch == '(' && l[b - 1].ch == ')') a++, b--;
            int tw = cells_width(l + a, b - a, F15B), pw = max(26, tw + 14);
            if (draw) { rounded(x, yc - 13, pw, 26, 13, T.line, 256); draw_cells(l + a, b - a, x + (pw - tw) / 2, yc, F15B, 200, T.text); }
            x += pw + 8; from = k;
            while (from < n && (l[from].ch <= 32 || l[from].ch == '-' || l[from].ch == ':')) from++;
        }
        if (draw) { draw_cells(l + from, to - from, x, yc, f, SW - x, T.muted); hit(x0 - 6, yc - 22, x - x0 + 12 + cells_width(l + from, to - from, f), 44, row, c, 0); }
        x += cells_width(l + from, to - from, f) + 26;
        c = n + 2;
    }
    return x - 26;
}

/* ---- the page ---------------------------------------------------------------- */
static int bar_row(const Cell *l) { u32 a = l[0].ch, b = l[COLS - 1].ch; return (a == 0x251c || a == 0x2560) && (b == 0x2524 || b == 0x2563); }

/* ---- the page of DBI's own FTP or HTTP server ---------------------------------- */
typedef struct { int r, c, n; } Code;
static int dark(const Cell *g, int r, int c) { return r >= 0 && r < S.rows && c >= 0 && c < COLS && g[r * COLS + c].ch == 0x2588; }
static int finder(const Cell *g, int r, int c) {                                        /* the square in three corners of a QR code */
    for (int j = 0; j < 7; j++) for (int i = 0; i < 7; i++) {
        int ring = min(min(i, j), 6 - max(i, j));
        if (dark(g, r + j, c + i) != (ring != 1)) return 0;
    }
    return 1;
}
static int find_code(const Cell *g, int r0, int r1, Code *q) {                          /* exactly one */
    int found = 0;
    for (int r = r0; r + 21 <= r1; r++) for (int c = 1; c + 21 < COLS; c++) if (finder(g, r, c))
        for (int n = 21; n <= 45 && r + n <= r1 && c + n < COLS; n += 4)
            if (finder(g, r, c + n - 7) && finder(g, r + n - 7, c)) { *q = (Code){r, c, n}; found++; break; }
    return found == 1;
}
static int trimmed(const Cell *l, int *a, int *b) {
    while (*a < *b && is_blank(l[*a].ch)) ++*a;
    while (*b > *a && is_blank(l[*b - 1].ch)) --*b;
    return *b > *a;
}
static int draw_step(const char *n, const char *s, int x, int y) {
    rounded(x, y - 14, 28, 28, 14, T.line, 256); draw_text(n, x + 14 - text_width(n, F15B) / 2, y, F15B, T.accent);
    draw_text(s, x + 42, y, F18, T.text);
    return y + 42;
}
static int draw_command(int x, int y, int room) {                                        /* returns its height */
    static const char send[] = "curl -g -T game.nsp ";
    int f = F21;
    while (f > F15 && text_width(send, f) + text_width(S.url, f) + 40 > room) f--;
    rounded(x, y, room, 56, 12, T.card, 256);
    draw_text(S.url, draw_text(send, x + 20, y + 28, f, T.text), y + 28, f, T.text);
    return 56;
}
static int same_text(const Cell *a, const Cell *b) { for (int i = 0; i < COLS; i++) if (a[i].ch != b[i].ch) return 0; return 1; }
static int has_address(const Cell *l) { for (int c = 1; c + 2 < COLS; c++) if (l[c].ch == ':' && l[c + 1].ch == '/' && l[c + 2].ch == '/') return 1; return 0; }

/* DBI's list has less room here than in DBI itself, and the address above the code moves out of it.
   1: the page is drawn; 2: files came in, only the top is drawn and S.page has their list */
static int draw_server(const Cell *g, int r0, int r1, int top, int bottom) {
    Code q; int title = 0, ta = 0, tb = 0, more = 0, full = S.url[0] && find_code(g, r0, r1, &q), ftp = S.url[0] == 'f';
    if (full) { S.server = 1; S.codec = q.c; S.coden = q.n; memcpy(S.title, g + 2 * COLS, sizeof S.title); }
    else if (!S.server || !same_text(S.title, g + 2 * COLS)) return 0;
    for (int r = r0; full && r < r1; r++) for (int side = 0; side < 2; side++) {
        int in = r >= q.r && r < q.r + q.n, a = side ? q.c + q.n : 1, b = side || !in ? COLS - 1 : q.c;
        if ((side && !in) || !trimmed(g + r * COLS, &a, &b) || (r < q.r && has_address(g + r * COLS))) continue;
        if (r == q.r - 1 || r == q.r - 2) title = r, ta = a, tb = b; else more = 1;
    }
    if (!full || more) {                                                                 /* without the code, or what is left of it */
        int r = r0, to = r0;
        for (; r < r1; r++) {
            const Cell *l = g + r * COLS; int code = 1;
            for (int c = 1; c < COLS - 1; c++) if (!is_blank(l[c].ch) && !(l[c].ch == 0x2588 && c >= S.codec && c < S.codec + S.coden)) code = 0;
            if (!code && !(full && r == title) && !(has_address(l) && r < r0 + 3)) break;
        }
        if (g != S.page) memcpy(S.page, g, S.rows * COLS * sizeof(Cell));
        for (; r < r1; r++) memcpy(S.page + to++ * COLS, g + r * COLS, COLS * sizeof(Cell));
        for (; to < r1; to++) for (int c = 1; c < COLS - 1; c++) S.page[to * COLS + c].ch = 32;
        if (ftp) draw_command(40, top + 14, SW - 80); else draw_text(S.url, 48, top + 42, F21B, T.text);
        return 2;
    }
    int m = min(460, bottom - top - 48) / (q.n + 8), size = m * (q.n + 8), x = 48, y = top + 28;
    rounded(x, y, size, size, 16, 0xffffff, 256);                                       /* dark on white, as phones expect it */
    for (int j = 0; j < q.n; j++) for (int i = 0; i < q.n; i++) if (dark(g, q.r + j, q.c + i)) fill(x + (i + 4) * m, y + (j + 4) * m, m, m, 0, 256);
    x += size + 48; y += 14;
    int room = SW - 40 - x;
    if (title) { draw_cells(g + title * COLS + ta, tb - ta, x, y, F21B, room, T.accent); y += 52; }
    draw_text("Address", x, y, F18, T.muted); y += 36;
    draw_text(S.url, x, y, text_width(S.url, F28B) > room ? F21B : F28B, T.text); y += 62;
    if (ftp) {
        draw_text("Send a file from a computer in this network", x, y, F18, T.muted); y += 44;
        y = draw_step("1", "Open Terminal on the computer", x, y);
        y = draw_step("2", "Type this, but drag your file in where it says game.nsp:", x, y) - 14;
        y += draw_command(x, y, room) + 32;
        draw_step("3", "Press Return and keep this page open until it is done", x, y);
    } else draw_text("Open it in the browser of a computer or phone in this network", x, y, F18, T.muted);
    return 1;
}

static void draw_page(const Cell *g) {
    int rows = S.rows, foot = -1, top = 64, x;
    const Cell *l = g + 2 * COLS, *st = g + (rows - 1) * COLS;
    for (int r = 6; r < rows - 1; r++) if (bar_row(g + r * COLS)) foot = r;
    if (foot >= 0 && rows - 1 - foot > 8) foot = -1;                                     /* a line inside the page */
    fill(0, 0, SW, SH, T.bg, 256);
    /* right side: clock, battery and network, with the version below */
    int a = COLS - 1, b, right = SW - 40;
    while (a > 1 && is_line(g[a].ch)) a--;
    b = a + 1; while (a > 0 && !(g[a].ch <= 32 && g[a - 1].ch <= 32) && !is_line(g[a].ch)) a--;
    a++; while (a < b && g[a].ch <= 32) a++;
    x = right;
    if (a > COLS / 2) { x -= cells_width(g + a, b - a, F18); draw_cells(g + a, b - a, x, 28, F18, 400, T.text); x -= 20; }
    else b = 0;
    x = status(st, x);
    int lo = right, free = x;
    for (int k = 0; k < 2; k++) {                                                       /* other notes in the frame */
        const Cell *q = k ? st : g; int e = k ? 40 : b ? a : COLS - 1, c = 1;
        while (c < e && is_blank(q[c].ch)) c++;
        while (e > c && is_blank(q[e - 1].ch)) e--;
        if (e <= c) continue;
        int app = !k && q[c].ch == 'D' && q[c + 1].ch == 'B' && q[c + 2].ch == 'I' && q[c + 3].ch == ':' ? 4 : 0;
        lo -= cells_width(q + c + app, e - c - app, F15); draw_cells(q + c + app, e - c - app, lo, 52, F15, 700, T.muted);
        if (app) { lo -= text_width(A->name, F15B); draw_text(A->name, lo, 52, F15B, T.muted); }
        lo -= 24;
    }
    if (g[COLS + 1].bg == 0x800000) {                                                   /* DBI is black with all the memory, blue without */
        int w = text_width("applet", F15B); rounded(lo - w - 16, 41, w + 16, 22, 11, T.line, 256); draw_text("applet", lo - w - 8, 52, F15B, T.yellow); lo -= w + 32;
    }
    /* title */
    a = 1; b = COLS - 1;
    while (a < b && is_blank(l[a].ch)) a++;
    while (b > a && is_blank(l[b - 1].ch)) b--;
    int a0 = a;
    draw_cells(l + a, b - a, 40, 38, F28B, max(300, min(free, lo) - 60), T.text);
    /* footer */
    int bottom = SH - 24;
    if (foot >= 0) {
        const Cell *q = g + foot * COLS; int e = COLS - 1;
        bottom = SH - 68;
        fill(40, SH - 56, SW - 80, 1, T.line, 256);
        while (e > 1 && is_line(q[e].ch)) e--;
        a = ++e; while (a > 1 && !is_line(q[a - 1].ch)) a--;
        int room = SW - 80;
        while (a < e && q[a].ch <= 32) a++;
        if (e > a) { int tw = cells_width(q + a, e - a, F15B); rounded(SW - 40 - tw - 24, SH - 41, tw + 24, 26, 13, T.accent, 256); draw_cells(q + a, e - a, SW - 40 - tw - 12, SH - 28, F15B, 600, T.on_accent); room -= tw + 40; }
        for (int r = foot + 1; r < rows - 1; r++) {
            const Cell *h = g + r * COLS; int any = 0;
            for (int c = 1; c < COLS - 1; c++) any |= !is_blank(h[c].ch);
            if (any) { hints(h, r, 40, SH - 28, 1, hints(h, r, 40, 0, 0, F18) - 40 <= room ? F18 : F15); break; }
        }
    }
    /* contents */
    int r0 = 5, r1 = foot >= 0 ? foot : rows - 1, np = 0; Box p[4];
    int server = draw_server(g, r0, r1, top, bottom);
    if (server == 1) return;
    if (server == 2) g = S.page, top += 70;
    for (int r = r0; r < min(r0 + 4, r1) && np < 4; r++) for (int c = 1; c < COLS - 1 && np < 4; c++)
        if (find_box(g, c, r, r1 - 1, &p[np]) && (p[np].y1 - p[np].y0) * 10 >= (r1 - r0) * 6) c = p[np++].x1;
    int base = r0;
    Rect area = {48, top + 14, SW - 96, bottom - top - 14};
    if (np) {
        int cw = (SW - 80) * 256 / (COLS - 2), rh = area.h * 256 / (r1 - r0);
        for (int i = 0; i < np; i++) {
            Box q = p[i]; int two = g[q.y0 * COLS + q.x0].ch == 0x2554;
            int px = 40 + ((q.x0 - 1) * cw >> 8), pw = ((q.x1 + 1 - q.x0) * cw >> 8) - 8, py = area.y + ((q.y0 - base) * rh >> 8), ph = ((q.y1 + 1 - q.y0) * rh >> 8) - 4;
            outline(px, py, pw, ph, 14, two ? 2 : 1, two ? T.accent : T.line, T.panel);
            Block b2 = {q.y0 + 1, q.y1, q.x0 + 1, q.x1, {px + 26, py + 12, pw - 52, ph - 24}, 0, 32, 45, 0, 0, 0, 0, T.panel};
            b2.cw = b2.at.w * 256 / (b2.c1 - b2.c0);
            read_block(g, &b2); draw_block(g, &b2);
            r0 = max(r0, q.y1 + 1);
        }
        if (r0 < r1) { Block b3 = {r0, r1, 1, COLS - 1, {48, bottom - 30, SW - 96, 28}, (SW - 96) * 256 / (COLS - 2), 26, 45, 0, 0, 0, 0, T.bg}; read_block(g, &b3); draw_block(g, &b3); }
        return;
    }
    Block m = {.r0 = r0, .r1 = r1, .c0 = 1, .c1 = COLS - 1, .at = area, .gap = 45, .surface = T.bg};
    m.raw = l[a0].ch == '/';                                                            /* the title is a path: a text file */
    int indent = 1, any = 0;
    for (int r = r0; r < r1; r++) if (g[r * COLS + 1].ch > 32) indent = 0;
    if (indent) m.c0 = 2, m.c1 = COLS - 3;
    m.cw = area.w * 256 / (m.c1 - m.c0);
    if (indent) for (int r = r0; r < r1; r++) for (int c = COLS - 3; c < COLS - 1; c++) if (g[r * COLS + c].ch > 32) m.c1 = max(m.c1, c + 1);
    m.cw = area.w * 256 / (m.c1 - m.c0);
    read_block(g, &m);
    for (int r = r0; r < r1; r++) any |= S.row[r].sel;
    m.hmax = any ? 44 : 27;
    if (m.skip >= 0) m.at.w -= 8;
    draw_block(g, &m);
}

/* ---- dialogs ----------------------------------------------------------------- */
static void draw_dialog(const Cell *g, Box q) {
    int title = -1, r0 = q.y0 + 1, tw = 0, multi = 0, menu = 0, w;
    fill(0, 0, SW, SH, 0, 120);
    for (int r = q.y0 + 1; r < q.y1; r++) { u32 c = g[r * COLS + q.x0].ch; if (c == 0x2560 || c == 0x251c) { title = r; break; } }
    Block b = {title >= 0 ? title + 1 : r0, q.y1, q.x0 + 1, q.x1, {0}, 0, 30, 45, 1, 0, 0, 0, T.card};
    const Cell *t = 0; int tn = 0;
    if (title >= 0) for (int r = r0; r < title; r++) {
        int a = b.c0, e = b.c1;
        while (a < e && is_blank(g[r * COLS + a].ch)) a++;
        while (e > a && is_blank(g[r * COLS + e - 1].ch)) e--;
        if (e > a) { t = g + r * COLS + a; tn = e - a; tw = cells_width(t, tn, F21B); break; }
    }
    read_block(g, &b);
    for (int r = b.r0; r < b.r1; r++) menu |= S.row[r].sel, multi |= S.row[r].n > 1;
    if (menu) { b.hmax = 42; b.gap = 12; int m0 = 99; for (int r = b.r0; r < b.r1; r++) if (S.row[r].n) m0 = min(m0, S.row[r].s[0].a); b.c0 = min(m0, b.c1 - 2); }
    else for (int r = b.r0; r < b.r1; r++) if (S.row[r].n == 1 && S.row[r].s[0].kind == TEXT) S.row[r].s[0].center = !multi || S.row[r].s[0].center;
    w = tw;
    for (int r = b.r0; r < b.r1; r++) for (int i = 0; i < S.row[r].n; i++) {
        Seg *s = &S.row[r].s[i];
        w = max(w, S.row[r].n == 1 && s->kind == TEXT ? cells_width(g + r * COLS + s->a, s->b - s->a, menu ? F21B : F18) : (b.c1 - b.c0) * 11);
    }
    for (int r = b.r0; r < b.r1; r++) if (menu && S.row[r].n == 1 && menu_icon(g + r * COLS + S.row[r].s[0].a, S.row[r].s[0].b - S.row[r].s[0].a)) { w += 40; break; }
    w = min(max(w + (menu ? 28 : 0), menu ? 340 : 420), SW - 200);
    int first = b.r0, last = b.r1, end = b.r1, head = t ? 64 : 0;
    while (first < last && S.row[first].type == BLANK) first++;
    while (last > first && S.row[last - 1].type == BLANK) last--;
    b.r0 = first; b.r1 = last; b.at.w = w; b.cw = w * 256 / (b.c1 - b.c0);
    int room = SH - 120 - head, hh = b.hmax;
    while (hh > 16 && block_height(&b, hh) > room) hh--;
    b.at.h = block_height(&b, hh);
    int cw = w + 64, ch = b.at.h + head + 48, x = (SW - cw) / 2, y = (SH - ch) / 2;
    u32 warn = b.bg, red = (warn & 255) > 90 && (warn >> 8 & 255) < 60 && (warn >> 16 & 255) < 60;
    for (int i = 18; i > 0; i -= 3) rounded(x - i, y - i + 8, cw + 2 * i, ch + 2 * i, 18 + i, 0, 14);
    outline(x, y, cw, ch, 18, 1, red ? T.red : T.line, red ? mix(T.card, T.red, 40) : T.card);
    if (red) b.surface = mix(T.card, T.red, 40);
    if (t) { draw_cells(t, tn, x + (cw - min(tw, w)) / 2, y + 38, F21B, w, T.text); fill(x + 1, y + head, cw - 2, 1, T.line, 256); }
    b.at.x = x + 32; b.at.y = y + head + 24;
    S.nhit = 0;
    draw_block(g, &b);
    b.r1 = end;
}

static int same_outside(const Cell *a, const Cell *b, Box q) {
    int diff = 0;
    for (int r = 1; r < S.rows - 1; r++) for (int c = 0; c < COLS; c++) {
        if (r >= q.y0 - 1 && r <= q.y1 + 1 && c >= q.x0 - 2 && c <= q.x1 + 2) continue;
        diff += a[r * COLS + c].ch != b[r * COLS + c].ch || a[r * COLS + c].bg != b[r * COLS + c].bg;
    }
    return diff < 60;
}
static int same_box(Box a, Box b) { return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1; }

/* DBI writes a dialog over the page, so the page below it is lost. Remember what was
   there before, to show the whole page behind the dialog. */
/* the icon of a game or an app: a card in the corner, in place of DBI's frame */
static int has_picture(void) {
    int n = 0, all = 0;
    for (int r = S.pic.y / 16; r < S.rows && r * 16 < S.pic.y + S.pic.h; r++) for (int c = S.pic.x / 16; c < COLS && c * 16 < S.pic.x + S.pic.w; c++) all++, n += S.imgcell[r][c];
    return n && n * 4 >= all;
}
static void draw_base(const Cell *g) {
    Rect p = S.pic; int foot = SH - 24, r0 = p.y / 16 - 1, c0 = p.x / 16 - 1, c1 = (p.x + p.w + 15) / 16;
    if (!S.nimg || !has_picture()) { draw_page(g); return; }
    memcpy(S.page, g, S.rows * COLS * sizeof(Cell));
    for (int r = max(5, r0); r < S.rows - 1; r++) for (int c = max(1, c0); c <= min(COLS - 2, c1); c++) if (r * 16 <= p.y + p.h && (is_line(g[r * COLS + c].ch) || S.imgcell[r][c])) S.page[r * COLS + c].ch = 32;
    draw_page(S.page);
    for (int r = 5; r < S.rows - 1; r++) if (bar_row(g + r * COLS)) foot = SH - 56;
    int x = SW - 60 - p.w, y = foot - 28 - p.h;
    outline(x - 12, y - 12, p.w + 24, p.h + 24, 18, 1, T.line, T.card);
    for (int j = 0; j < p.h; j++) memcpy(S.fb + (y + j) * S.stride + x, S.image + (p.y + j) * SW + p.x, p.w * 4);
}

static void draw_screen(const Cell *g) {
    int rows = S.rows, n = rows * COLS, found = 0, k; Box q = {0}, c;
    for (int r = 5; r < rows - 2; r++) for (int x = 1; x < COLS - 3; x++)
        if (find_box(g, x, r, rows - 2, &c) && !(r < 9 && (c.y1 - c.y0) * 10 >= (rows - 10) * 6)) {
            int inside = found && c.x0 > q.x0 && c.x1 < q.x1 && c.y0 > q.y0 && c.y1 < q.y1;
            if (!found || inside || (c.x1 - c.x0) * (c.y1 - c.y0) < (q.x1 - q.x0) * (q.y1 - q.y0)) q = c;
            found = 1;
        }
    if (!found) { memcpy(S.grid[0], g, n * sizeof(Cell)); S.box[0] = (Box){0}; S.depth = 1; draw_base(S.grid[0]); return; }
    for (k = S.depth - 1; k >= 0; k--) if (!same_box(S.box[k], q) && same_outside(g, S.grid[k], q)) break;
    if (k < 0) {
        k = 0; memcpy(S.grid[0], g, n * sizeof(Cell)); S.box[0] = (Box){0};
        u32 bg = common_bg(g, 5, 7, 1, COLS - 1);
        for (int r = max(5, q.y0 - 1); r <= min(rows - 2, q.y1 + 1); r++) if (!bar_row(g + r * COLS))      /* cut off, so better gone */
            for (int x = 1; x < COLS - 1; x++) S.grid[0][r * COLS + x] = (Cell){32, 0xffffff, bg, 0};
    }
    k = min(k, DEPTH - 2);
    memcpy(S.grid[0], g, COLS * sizeof(Cell)); memcpy(S.grid[0] + n - COLS, g + n - COLS, COLS * sizeof(Cell));
    memcpy(S.grid[k + 1], g, n * sizeof(Cell)); S.box[k + 1] = q; S.depth = k + 2;
    draw_base(S.grid[0]);
    for (int i = 1; i <= k + 1; i++) draw_dialog(S.grid[i], S.box[i]);
}

/* Pictures (icons, screenshots, books) have a place in pixels, and a few screens have no
   frame: keep DBI's grid for these, only with the new letters and colours. */
static void draw_plain(const Cell *g) {
    fill(0, 0, SW, SH, T.bg, 256);
    u32 bg = common_bg(g, 0, S.rows, 0, COLS);
    for (int r = 0; r < S.rows; r++) {
        const Cell *l = g + r * COLS; int rh = S.nimg ? 16 : SH / S.rows, y = r * rh;          /* pictures need the old places */
        hit(0, y, SW, rh, r, 0, 4096);
        for (int c = 0; c < COLS; c++) {
            if (l[c].bg != bg) fill(c * 16, y, 16, rh, light(l[c].bg) ? T.accent : l[c].bg ? mix(T.bg, colour(l[c].bg), 70) : T.select, 256);
            if (is_line(l[c].ch)) {
                u32 h = l[c].ch; int v = h == 0x2502 || h == 0x2551, z = h == 0x2500 || h == 0x2550;
                int up = r && is_line(l[c - COLS].ch), dn = r + 1 < S.rows && is_line(l[c + COLS].ch), lf = c && is_line(l[c - 1].ch), rt = c + 1 < COLS && is_line(l[c + 1].ch);
                if (!v) fill(c * 16 + (lf || z ? 0 : 8), y + rh / 2, (rt || z ? 16 : 8) - (lf || z ? 0 : 8), 1, T.line, 256);
                if (!z) fill(c * 16 + 8, y + (up || v ? 0 : rh / 2), 1, (dn || v ? rh : rh / 2) - (up || v ? 0 : rh / 2), T.line, 256);
            } else if (is_block(l[c].ch)) fill(c * 16, y, 16, rh, colour(l[c].fg) == T.text ? T.accent : colour(l[c].fg), 256);
        }
        for (int c = 0; c < COLS;) {
            if (is_blank(l[c].ch) || is_block(l[c].ch)) { c++; continue; }
            int e = c + 1; while (e < COLS && !is_blank(l[e].ch) && !is_block(l[e].ch)) e++;
            draw_cells(l + c, e - c, c * 16, y + rh / 2, F15, (e - c) * 16 + 12, light(l[c].bg) ? T.on_accent : 0xffffffff);
            c = e;
        }
        for (int c = 0; c < COLS; c++) if (S.imgcell[r][c]) for (int j = 0; j < 16; j++) memcpy(S.fb + (y + j) * S.stride + c * 16, S.image + (y + j) * SW + c * 16, 64);
    }
    for (int r = S.rows; r < MAXROWS; r++) for (int c = 0; c < COLS; c++)
        if (S.imgcell[r][c]) for (int j = 0; j < 16; j++) memcpy(S.fb + (r * 16 + j) * S.stride + c * 16, S.image + (r * 16 + j) * SW + c * 16, 64);
}

static void setup(void) { if (S.magic != MAGIC) { memset(&S, 0, sizeof S); S.magic = MAGIC; } }

void ui_draw(const Cell *g, int cols, int rows, u32 *fb, int stride, const u8 *font) {
    setup();
    S.fb = fb; S.stride = stride; S.rows = rows; S.font = font; S.nhit = 0;
    if (!fb || !g || cols != COLS || rows > MAXROWS || rows < 20 || stride < SW) return;
    if ((S.nimg && has_picture() && S.pic.w > SW / 3) || !bar_row(g + 4 * COLS)) draw_plain(g); else draw_screen(g);
}

/* ---- entry points, called from DBI ------------------------------------------- */
#define AT(p, o, t) (*(t *)((u8 *)(p) + (o)))

/* keep the last address that DBI wrote, for draw_server */
static void read_address(const Cell *g, int x, int y) {
    u32 c = g[y * COLS + x].ch; int i = 0;
    if (x != S.lastx + 1 || y != S.lasty) S.nword = 0;
    S.lastx = x; S.lasty = y;
    if (c <= 32 || c >= 127) { S.nword = 0; return; }
    if (S.nword >= (int)sizeof S.word - 1) return;
    S.word[S.nword++] = c; S.word[S.nword] = 0;
    while (S.word[i] && !(S.word[i] == ':' && S.word[i + 1] == '/' && S.word[i + 2] == '/')) i++;
    if (i && S.word[i]) memcpy(S.url, S.word, sizeof S.url);
}

/* in place of the drawing of one cell: text over a picture removes it there */
void ui_cell(void *con, unsigned x, unsigned y) {
    x &= 255; y &= 255;
    setup();
    if (con && AT(con, 0x1c4, int) == COLS && x < COLS && y < (unsigned)min(AT(con, 0x1c8, int), MAXROWS)) read_address(AT(con, 0x1d8, const Cell *), x, y);
    if (!S.nimg || x >= COLS || y >= MAXROWS) return;
    for (int r = y, last = r == S.rows - 1 ? MAXROWS - 1 : r; r <= last; r++) if (S.imgcell[r][x]) { S.imgcell[r][x] = 0; S.nimg--; }     /* DBI has no rows below its last one */
}
/* in place of the drawing of a picture: 3 bytes per pixel, 4 bytes per pixel, one colour */
static void picture(int x, int y, int w, int h, const u8 *p, int size) {
    setup();
    if (!p || w <= 0 || h <= 0) return;
    if (size && x >= 0 && y >= 0 && x + w <= SW && y + h <= SH) S.pic = (Rect){x, y, w, h};
    else S.pic = (Rect){0, 0, SW, SH};
    for (int r = max(0, y / 16); r <= min(MAXROWS - 1, (y + h - 1) / 16); r++) for (int c = max(0, x / 16); c <= min(COLS - 1, (x + w - 1) / 16); c++)
        if (!S.imgcell[r][c]) {
            S.imgcell[r][c] = 1; S.nimg++;
            for (int j = 0; j < 16; j++) for (int i = 0; i < 16; i++) S.image[(r * 16 + j) * SW + c * 16 + i] = T.bg;
        }
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) if ((unsigned)(x + i) < SW && (unsigned)(y + j) < SH) {
        const u8 *q = p + (size ? (j * w + i) * size : 0); S.image[(y + j) * SW + x + i] = q[0] | q[1] << 8 | q[2] << 16;
    }
}
void ui_image(void *con, int x, int y, int w, int h, const u8 *rgb) { (void)con; picture(x, y, w, h, rgb, 3); }
void ui_screen(void *con, int x, int y, int w, int h, const u8 *rgba) { (void)con; if (!(x | y) && w == SW && h == SH) picture(x, y, w, h, rgba, 4); }
void ui_fill(void *con, int x, int y, int w, int h, u32 colour) { (void)con; picture(x, y, w, h, (const u8 *)&colour, 0); }
/* in place of turning the picture around, for DBI's setting: done when the new page is ready */
void ui_rotate(void *con) { (void)con; setup(); S.rotate = 1; }
static void rotate(u32 *fb, int stride) {
    for (int y = 0; y < SH / 2; y++) for (int x = 0; x < SW; x++) {
        u32 *a = fb + y * stride + x, *b = fb + (SH - 1 - y) * stride + SW - 1 - x, t = *a; *a = *b; *b = t;
    }
}

/* a touch at (x, y) on the new page -> the same thing on DBI's grid */
void ui_map(u32 *x, u32 *y) {
    int px = *x, py = *y;
    if (S.magic != MAGIC || !S.nhit) return;
    for (int i = S.nhit - 1; i >= 0; i--) {
        Hit *h = &S.hit[i];
        if (px < h->r.x || px >= h->r.x + h->r.w || py < h->r.y || py >= h->r.y + h->r.h) continue;
        int c = h->col + (h->cw ? max(0, px - h->r.x - 12) * 256 / h->cw : 0);
        *x = min(c, COLS - 1) * 16 + 8; *y = h->row * 16 + 8;
        return;
    }
    *x = *y = 0;
}
#ifndef UI_HOST
void dbi_frame_end(void *fb);
u64 dbi_touch_read(void *state, u64 n);
void ui_present(void *fb) {                                                             /* fb is inside the console object */
    u8 *con = (u8 *)fb - 0x238; const u8 *font = AT(con, 0x178, const u8 *);
    ui_draw(AT(con, 0x1d8, const Cell *), AT(con, 0x1c4, int), AT(con, 0x1c8, int), AT(con, 0x288, u32 *), AT(con, 0x290, int), font);
    if (S.rotate) S.rotate = 0, rotate(AT(con, 0x288, u32 *), AT(con, 0x290, int));
    dbi_frame_end(fb);
}
u64 ui_touch(u8 *state, u64 n) {
    u64 got = dbi_touch_read(state, n);
    if (got) for (int i = 0; i < min(16, AT(state, 8, int)); i++) ui_map(&AT(state, 0x10 + 0x28 * i + 0x10, u32), &AT(state, 0x10 + 0x28 * i + 0x14, u32));
    return got;
}
#endif
