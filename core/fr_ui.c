/* FastRevers: the settings window (see fr_ui.h). */
#include "fr_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#pragma warning(disable : 4996)
#endif

#define BG 0x1f1f20u
#define SIDE 0x18181au
#define ROW 0x29292bu
#define HOVER 0x353538u
#define LINE 0x3a3a3du
#define INK 0xf3efe8u
#define DIM 0xb5b0a8u
#define EDGE 0x77736du
#define ACC 0xffa552u
#define ON 0x1d1a16u
#define BOARD 0x101011u
#define CARD_TOP 0x343436u
#define CARD_BOTTOM 0x28282au
#define FLAP 0x47474au
#define CREAM 0xf5ead6u

enum { NAV_W = 212, PAD = 22, TURN = 260 };

/* Item ids: kind * 1000 + number. */
enum { K_NAV = 1, K_OPT, K_HK, K_HKX, K_SWK, K_DEFAULTS, K_DO, K_FIELD, K_ADD, K_WORD };
#define ID(kind, n) ((kind) * 1000 + (n))
#define KIND(id) ((id) / 1000)
#define NUM(id) ((id) % 1000)

static const char *tr(const FrUi *u, const char *ru, const char *en) { return u->host->ru ? ru : en; }
static int has(const FrUi *u, unsigned bit) { return (u->host->has & bit) != 0; }

/* ------------------------------------------------------------------ the board */
static size_t char_len(const char *s)
{
    unsigned char c = (unsigned char)*s;
    size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4, i = 1;
    while (i < n && ((unsigned char)s[i] & 0xC0) == 0x80)
        i++;
    return i;
}

static void cells(char out[6][5], const char *word)
{
    for (int i = 0; i < 6; i++) {
        size_t n = *word ? char_len(word) : 0;
        memcpy(out[i], word, n);
        out[i][n] = 0;
        word += n;
    }
}

static void board_put(FrUi *u, char w[6][5], int fix, double at)
{
    for (int i = 0; i < 6; i++) {
        if (u->start[i] >= 0) {  /* still turning: it lands at once */
            memcpy(u->cur[i], u->next[i], 5);
            u->cur_fix[i] = u->next_fix[i];
        }
        memcpy(u->next[i], w[i], 5);
        u->next_fix[i] = fix;
        u->start[i] = at + i * 45;
    }
}

/* Shows "from", then turns it into "to"; with "to" NULL the word stays as it is. */
static void demo(FrUi *u, const char *from, const char *to, const char *name)
{
    char w[6][5];
    cells(w, from);
    board_put(u, w, 0, u->now);
    u->then_at = -1;
    if (to) {
        cells(u->then, to);
        u->then_at = u->now + 900;
        snprintf(u->caption, sizeof u->caption, "%s: %s \xE2\x86\x92 %s", name, from, to);
    } else {
        snprintf(u->caption, sizeof u->caption, "%s%s", name,
                 tr(u, ": выключено, слово не меняется", ": off, the word stays"));
    }
}

typedef struct { int opt; const char *ru, *en, *ru2, *en2, *from, *to; } Opt;
static const Opt kFix[] = {
    {FR_AUTO, "Автопереключение", "Auto-switching", "Слово исправляется само, когда вы нажимаете пробел",
     "A word is fixed by itself when you press Space", "ghbdtn", "привет"},
    {FR_SHIFT, "Двойной Shift", "Double Shift", "Два быстрых нажатия исправляют последнее слово",
     "Two quick presses fix the last word", "руддщ", "hello"},
    {FR_BACKUNDO, "Отмена клавишей Backspace", "Undo with Backspace",
     "Backspace сразу после исправления возвращает слово", "Backspace right after a fix brings the word back",
     "привет", "ghbdtn"},
    {FR_TWOCAPS, "Две заглавные в начале слова", "Two capitals at the start", "ПРивет превращается в Привет",
     "HEllo becomes Hello", "ПРивет", "Привет"},
    {FR_SOUND, "Звук при исправлении", "Sound on every fix", "Короткий сигнал, когда слово исправлено",
     "A short sound when a word is fixed", NULL, NULL},
};
enum { NFIX = sizeof kFix / sizeof kFix[0] };
static const Opt kKeys[FR_HOTKEYS] = {
    {0, "Исправить последнее слово", "Fix the last word", "", "", "руддщ", "hello"},
    {1, "Исправить выделенный текст", "Fix the selected text", "", "", "ghbdtn", "привет"},
    {2, "Сменить регистр выделенного", "Change the case of the selection", "", "", "привет", "ПРИВЕТ"},
    {3, "Транслитерация выделенного", "Transliterate the selection", "", "", "привет", "privet"},
};

static void demo_opt(FrUi *u, int i)
{
    const Opt *o = &kFix[i];
    const char *name = tr(u, o->ru, o->en);
    char mac[64];
    if (!o->from)
        return;
    if (o->opt == FR_BACKUNDO && has(u, FR_ON_MAC)) {
        snprintf(mac, sizeof mac, "%s", tr(u, "Отмена клавишей Delete", "Undo with Delete"));
        name = mac;
    }
    if (o->opt == FR_TWOCAPS && !u->host->ru)
        demo(u, "HEllo", u->host->get(o->opt) ? "Hello" : NULL, name);
    else
        demo(u, o->from, u->host->get(o->opt) ? o->to : NULL, name);
}

static void demo_hotkey(FrUi *u, int i)
{
    char b[80] = "";
    u->host->hk_name(i, b, sizeof b);
    demo(u, kKeys[i].from, b[0] ? kKeys[i].to : NULL, tr(u, kKeys[i].ru, kKeys[i].en));
}

static void show_tab(FrUi *u, int tab)
{
    u->tab = tab;
    u->scroll = 0;
    u->recording = -1;
    u->then_at = -1;
    if (tab == FR_TAB_FIX) {
        demo_opt(u, 0);
    } else if (tab == FR_TAB_KEYS) {
        if (has(u, FR_HAS_HOTKEYS))
            demo_hotkey(u, 0);
        else
            demo_opt(u, 1);
    } else if (tab == FR_TAB_ABOUT) {
        char v[16], w[6][5];
        snprintf(v, sizeof v, "FR %.3s", u->host->version);
        cells(w, v);
        board_put(u, w, 1, u->now);
        snprintf(u->caption, sizeof u->caption, "FastRevers %s", u->host->version);
    }
}

/* ------------------------------------------------------------------ exceptions.txt */
/* The i-th entry (a word or @program); 0 when there are no more. line/end: the whole line in the file. */
static int entry(const FrUi *u, int i, const char **s, size_t *n, size_t *line, size_t *end)
{
    size_t p = 0;
    if (u->exc_len >= 3 && !memcmp(u->exc, "\xEF\xBB\xBF", 3))
        p = 3;
    while (p < u->exc_len) {
        size_t e = p, a = p, b;
        while (e < u->exc_len && u->exc[e] != '\n')
            e++;
        b = e;
        while (a < b && strchr(" \t\r", u->exc[a]))
            a++;
        while (b > a && strchr(" \t\r", u->exc[b - 1]))
            b--;
        if (b > a && u->exc[a] != '#' && i-- == 0) {
            *s = u->exc + a;
            *n = b - a;
            *line = p;
            *end = e < u->exc_len ? e + 1 : e;
            return 1;
        }
        p = e + 1;
    }
    return 0;
}

static void exc_load(FrUi *u)
{
    free(u->exc);
    u->exc_len = 0;
    u->exc = u->host->exc_read(&u->exc_len);
    if (!u->exc)
        u->exc_len = 0;
}

static void exc_save(FrUi *u, char *data, size_t len)
{
    u->host->exc_write(data, len);
    free(data);
    exc_load(u);
}

static void exc_remove(FrUi *u, int i)
{
    const char *s;
    size_t n, a, b;
    char want[256];
    if (!entry(u, i, &s, &n, &a, &b) || n >= sizeof want)
        return;
    memcpy(want, s, n);
    exc_load(u);  /* the program may have added a word meanwhile: find the same entry again */
    for (i = 0; entry(u, i, &s, &n, &a, &b); i++)
        if (n < sizeof want && !memcmp(want, s, n) && (i >= 0)) {
            char *d = (char *)malloc(u->exc_len + 1);
            if (!d)
                return;
            memcpy(d, u->exc, a);
            memcpy(d + a, u->exc + b, u->exc_len - b);
            exc_save(u, d, u->exc_len - (b - a));
            return;
        }
}

static void exc_add_one(FrUi *u, const char *w, size_t wn)
{
    const char *s;
    size_t n, a, b;
    exc_load(u);
    for (int i = 0; entry(u, i, &s, &n, &a, &b); i++)
        if (n == wn && !memcmp(s, w, n))
            return;
    int crlf = u->exc && memchr(u->exc, '\r', u->exc_len) != NULL;
    char *d = (char *)malloc(u->exc_len + wn + 5);
    if (!d)
        return;
    size_t len = u->exc_len;
    if (len)
        memcpy(d, u->exc, len);
    if (len && d[len - 1] != '\n') {
        if (crlf) d[len++] = '\r';
        d[len++] = '\n';
    }
    memcpy(d + len, w, wn);
    len += wn;
    if (crlf) d[len++] = '\r';
    d[len++] = '\n';
    exc_save(u, d, len);
}

static void exc_add(FrUi *u)
{
    char *p = u->edit;
    while (*p == ' ')
        p++;
    size_t n = strlen(p);
    while (n && p[n - 1] == ' ')
        n--;
    p[n] = 0;
    if (*p == '@') {  /* a program: its name may have spaces */
        if (n > 1)
            exc_add_one(u, p, n);
    } else {
        while (*p) {
            size_t k = strcspn(p, " ");
            if (k && *p != '#')
                exc_add_one(u, p, k);
            p += k;
            while (*p == ' ')
                p++;
        }
    }
    u->edit[0] = 0;
    u->scroll = 1e6f;  /* new words are at the end */
}

/* ------------------------------------------------------------------ drawing */
typedef struct { FrUi *u; const FrDraw *d; float top, bottom; int clipped; } Pen;

static void rect(Pen *p, float x, float y, float w, float h, float r, uint32_t c)
{
    p->d->rect(p->d->ctx, x, y, w, h, r, FR_ROUND_ALL, c);
}

static void text(Pen *p, float x, float y, const char *s, float size, int bold, uint32_t c, int align)
{
    p->d->text(p->d->ctx, x, y, s, size, bold, c, align);
}

/* Remembers a place that can be clicked and shows the keyboard focus around it. */
static int item(Pen *p, int id, float x, float y, float w, float h, float r)
{
    FrUi *u = p->u;
    if (u->count < (int)(sizeof u->items / sizeof u->items[0]))
        u->items[u->count++] = (FrItem){id, x, y, w, h};
    if (u->keyboard && u->focus == id) {
        rect(p, x - 4, y - 4, w + 8, h + 8, r + 4, ACC);
        rect(p, x - 2, y - 2, w + 4, h + 4, r + 2, KIND(id) == K_NAV ? SIDE : BG);
    }
    return u->hover == id;
}

static float button(Pen *p, int id, float x, float y, const char *s, int main)
{
    float w = p->d->width(p->d->ctx, s, 14, main) + 32;
    int over = item(p, id, x, y, w, 36, 7);
    rect(p, x, y, w, 36, 7, main ? ACC : EDGE);
    if (!main)
        rect(p, x + 1, y + 1, w - 2, 34, 6, over ? HOVER : ROW);
    text(p, x + w / 2, y + 18, s, 14, main, main ? ON : INK, FR_ALIGN_CENTER);
    return w;
}

static void toggle(Pen *p, int id, float right, float y, int on, int enabled)
{
    float x = right - 44;
    if (enabled)
        item(p, id, x, y, 44, 24, 12);
    if (on) {
        rect(p, x, y, 44, 24, 12, enabled ? ACC : EDGE);
        rect(p, x + 25, y + 5, 14, 14, 7, ON);
    } else {
        rect(p, x, y, 44, 24, 12, enabled ? DIM : LINE);
        rect(p, x + 2, y + 2, 40, 20, 10, BG);
        rect(p, x + 5, y + 5, 14, 14, 7, enabled ? DIM : LINE);
    }
}

static float row(Pen *p, float x, float y, float w, const char *name, const char *sub, int enabled)
{
    float h = 56;
    if (sub && *sub) {
        text(p, x + 2, y + 19, name, 15, 0, enabled ? INK : EDGE, FR_ALIGN_LEFT);
        text(p, x + 2, y + 38, sub, 13, 0, enabled ? DIM : EDGE, FR_ALIGN_LEFT);
    } else {
        text(p, x + 2, y + h / 2, name, 15, 0, enabled ? INK : EDGE, FR_ALIGN_LEFT);
    }
    rect(p, x, y + h - 1, w, 1, 0, LINE);
    return y + h;
}

static float option(Pen *p, float x, float y, float w, int opt, const char *name, const char *sub, int enabled)
{
    float e = row(p, x, y, w, name, sub, enabled);
    toggle(p, ID(K_OPT, opt), x + w - 2, y + 16, enabled && p->u->host->get(opt), enabled);
    return e;
}

static void clip_to(Pen *p, float x, float y, float w, float h)
{
    float a = y > p->top ? y : p->top, b = y + h < p->bottom ? y + h : p->bottom;
    p->d->clip(p->d->ctx, x, a, w, b > a ? b - a : 0);
}

static void half(Pen *p, float x, float y, float w, float h, int lower, const char *s, int fix)
{
    float y0 = lower ? y + h / 2 : y;
    p->d->rect(p->d->ctx, x, y0, w, h / 2, 7, lower ? FR_ROUND_BOTTOM : FR_ROUND_TOP, lower ? CARD_BOTTOM : CARD_TOP);
    if (*s) {
        clip_to(p, x, y0, w, h / 2);
        text(p, x + w / 2, y + h / 2 - 3, s, 46, 1, fix ? ACC : CREAM, FR_ALIGN_CENTER);
        clip_to(p, 0, p->top, 1e5f, p->bottom - p->top);
    }
}

/* Six cards like on a station board. A card turns: the flap falls from the top half over the bottom one. */
static float board(Pen *p, float x, float y, float w, int *moving)
{
    FrUi *u = p->u;
    const float cw = 54, ch = 70, gap = 6;
    float cx = x + (w - 6 * cw - 5 * gap) / 2, cy = y + 16;
    rect(p, x, y, w, 128, 12, BOARD);
    if (u->then_at >= 0 && u->now >= u->then_at) {
        board_put(u, u->then, 1, u->now);
        u->then_at = -1;
    }
    if (u->then_at >= 0)
        *moving = 1;
    for (int i = 0; i < 6; i++, cx += cw + gap) {
        double t = u->start[i] < 0 ? -1 : (u->now - u->start[i]) / TURN;
        if (u->start[i] >= 0 && (t >= 1 || u->host->calm || !strcmp(u->cur[i], u->next[i]))) {
            memcpy(u->cur[i], u->next[i], 5);
            u->cur_fix[i] = u->next_fix[i];
            u->start[i] = -1;
        }
        if (u->start[i] < 0 || t <= 0) {
            half(p, cx, cy, cw, ch, 0, u->cur[i], u->cur_fix[i]);
            half(p, cx, cy, cw, ch, 1, u->cur[i], u->cur_fix[i]);
        } else {
            float mid = cy + ch / 2, k = (float)(t < 0.5 ? 1 - 2 * t : 2 * t - 1) * ch / 2;
            half(p, cx, cy, cw, ch, 0, u->next[i], u->next_fix[i]);
            half(p, cx, cy, cw, ch, 1, u->cur[i], u->cur_fix[i]);
            if (k >= 1)
                p->d->rect(p->d->ctx, cx, t < 0.5 ? mid - k : mid, cw, k, 5, t < 0.5 ? FR_ROUND_TOP : FR_ROUND_BOTTOM, FLAP);
        }
        if (u->start[i] >= 0)
            *moving = 1;
        rect(p, cx, cy + ch / 2 - 0.5f, cw, 1, 0, BOARD);
    }
    text(p, x + w / 2, y + 107, u->caption, 14, 0, 0xcfc8bcu, FR_ALIGN_CENTER);
    return y + 128 + 10;
}

static float keycap(Pen *p, float right, float y, const char *s)
{
    float w = p->d->width(p->d->ctx, s, 14, 0) + 24;
    rect(p, right - w, y, w, 30, 6, EDGE);
    rect(p, right - w + 1, y + 1, w - 2, 28, 5, ROW);
    text(p, right - w / 2, y + 15, s, 14, 0, INK, FR_ALIGN_CENTER);
    return right - w - 8;
}

static float defaults_row(Pen *p, float x, float y)
{
    float w = button(p, ID(K_DEFAULTS, 0), x, y + 12, tr(p->u, "Вернуть по умолчанию", "Restore defaults"), 0);
    text(p, x + w + 14, y + 30, tr(p->u, "Изменения сохраняются сразу", "Changes are saved at once"), 13, 0, DIM, FR_ALIGN_LEFT);
    return y + 48;
}

static float page_keys(Pen *p, float x, float y, float w)
{
    FrUi *u = p->u;
    if (!has(u, FR_HAS_HOTKEYS)) {
        float e = row(p, x, y, w, tr(u, "Исправить последнее слово", "Fix the last word"),
                      tr(u, "Ещё раз: вернуть как было", "Again: back as it was"), 1);
        float r = x + w - 2;
        if (!has(u, FR_ON_MAC))
            r = keycap(p, r, y + 13, "Pause");
        if (u->host->get(FR_SHIFT))
            keycap(p, r, y + 13, "Shift, Shift");
        else if (has(u, FR_ON_MAC))
            text(p, r, y + 28, tr(u, "двойной Shift выключен", "double Shift is off"), 13, 0, DIM, FR_ALIGN_RIGHT);
        y = e;
        if (has(u, FR_ON_MAC)) {
            e = row(p, x, y, w, tr(u, "Исправить выделенный текст", "Fix the selected text"),
                    tr(u, "Когда только что набранного слова нет", "When no word was just typed"), 1);
            if (u->host->get(FR_SHIFT))
                keycap(p, x + w - 2, y + 13, "Shift, Shift");
            y = option(p, x, e, w, FR_RCMD, tr(u, "Правый \xE2\x8C\x98 переключает раскладку", "Right \xE2\x8C\x98 switches the layout"),
                       tr(u, "Одно короткое нажатие", "One short press"), 1);
        }
        return y;
    }
    for (int i = 0; i < FR_HOTKEYS; i++) {
        char b[80] = "";
        float bx = x + w - 2 - 36 - 8 - 168, by = y + 10;
        int rec = u->recording == i, over;
        u->host->hk_name(i, b, sizeof b);
        row(p, x, y, w, tr(u, kKeys[i].ru, kKeys[i].en), NULL, 1);
        over = item(p, ID(K_HK, i), bx, by, 168, 36, 7);
        rect(p, bx, by, 168, 36, 7, rec ? ACC : EDGE);
        rect(p, bx + (rec ? 2 : 1), by + (rec ? 2 : 1), rec ? 164.f : 166.f, rec ? 32.f : 34.f, 6, over ? HOVER : ROW);
        text(p, bx + 84, by + 18, rec ? tr(u, "Нажмите клавиши", "Press the keys") : b[0] ? b : tr(u, "Нет", "None"), 14, 0,
             b[0] && !rec ? INK : DIM, FR_ALIGN_CENTER);
        over = item(p, ID(K_HKX, i), bx + 176, by, 36, 36, 7);
        rect(p, bx + 176, by, 36, 36, 7, LINE);
        rect(p, bx + 177, by + 1, 34, 34, 6, over ? HOVER : ROW);
        text(p, bx + 194, by + 18, "\xC3\x97", 18, 0, INK, FR_ALIGN_CENTER);
        y += 56;
    }
    {
        const char *names[3] = {tr(u, "Нет", "None"), "Caps Lock", tr(u, "Правый Ctrl", "Right Ctrl")};
        int v = u->host->swk_get();
        float r = x + w - 2, ws[3], sum = 0;
        for (int i = 0; i < 3; i++)
            sum += ws[i] = p->d->width(p->d->ctx, names[i], 14, 0) + 24;
        row(p, x, y, w, tr(u, "Раскладка одной клавишей", "Switch the layout with one key"),
            v == 1 ? tr(u, "Заглавные буквы: Shift + Caps Lock", "Capitals: Shift + Caps Lock")
                   : tr(u, "Сочетание Windows тоже работает", "The Windows shortcut works too"), 1);
        rect(p, r - sum - 8, y + 10, sum + 8, 36, 8, EDGE);
        rect(p, r - sum - 7, y + 11, sum + 6, 34, 7, ROW);
        for (float cx = r - sum - 4, i = 0; i < 3; cx += ws[(int)i], i++) {
            int k = (int)i, over = item(p, ID(K_SWK, k), cx, y + 14, ws[k], 28, 5);
            if (v == k || over)
                rect(p, cx, y + 14, ws[k], 28, 5, v == k ? ACC : HOVER);
            text(p, cx + ws[k] / 2, y + 28, names[k], 14, 0, v == k ? ON : INK, FR_ALIGN_CENTER);
        }
        y += 56;
    }
    return defaults_row(p, x, y);
}

static float page_exceptions(Pen *p, float x, float y, float w)
{
    FrUi *u = p->u;
    const char *s, *add = tr(u, "Добавить", "Add");
    size_t n, a, b;
    float bw = p->d->width(p->d->ctx, add, 14, 1) + 32, fw = w - bw - 10, cx = x;
    text(p, x, y + 9, tr(u, "FastRevers не трогает эти слова. Отменили исправление: слово попадёт сюда само.",
                         "FastRevers leaves these words alone. Undo a fix, and its word gets here by itself."), 13, 0, DIM, FR_ALIGN_LEFT);
    text(p, x, y + 29, tr(u, "Программа целиком: @ и её имя, например @code.", "A whole program: @ and its name, for example @code."),
         13, 0, DIM, FR_ALIGN_LEFT);
    y += 48;
    item(p, ID(K_FIELD, 0), x, y, fw, 36, 7);
    rect(p, x, y, fw, 36, 7, u->focus == ID(K_FIELD, 0) ? ACC : EDGE);
    rect(p, x + 1, y + 1, fw - 2, 34, 6, ROW);
    if (u->edit[0] || u->focus == ID(K_FIELD, 0)) {
        float tw = p->d->width(p->d->ctx, u->edit, 15, 0);
        clip_to(p, x + 8, y, fw - 16, 36);
        float tx = tw > fw - 28 ? x + fw - 14 - tw : x + 12;
        text(p, tx, y + 18, u->edit, 15, 0, INK, FR_ALIGN_LEFT);
        if (u->focus == ID(K_FIELD, 0))
            rect(p, tx + tw + 1, y + 9, 1.5f, 18, 0, ACC);
        clip_to(p, 0, p->top, 1e5f, p->bottom - p->top);
    } else {
        text(p, x + 12, y + 18, tr(u, "Новое слово", "New word"), 15, 0, DIM, FR_ALIGN_LEFT);
    }
    button(p, ID(K_ADD, 0), x + fw + 10, y, add, 1);
    y += 50;
    int i = 0;
    for (; i < 500 && entry(u, i, &s, &n, &a, &b); i++) {
        char word[256];
        size_t k = n < sizeof word - 1 ? n : sizeof word - 1;
        memcpy(word, s, k);
        while (k && ((unsigned char)word[k - 1] & 0xC0) == 0x80 && k == sizeof word - 1)
            k--;
        word[k] = 0;
        float ww = p->d->width(p->d->ctx, word, 14, 0) + 46;
        if (ww > w) ww = w;
        if (cx + ww > x + w) {
            cx = x;
            y += 42;
        }
        rect(p, cx, y, ww, 34, 7, LINE);
        rect(p, cx + 1, y + 1, ww - 2, 32, 6, ROW);
        text(p, cx + 12, y + 17, word, 14, 0, INK, FR_ALIGN_LEFT);
        if (item(p, ID(K_WORD, i), cx + ww - 32, y + 2, 30, 30, 6))
            rect(p, cx + ww - 32, y + 2, 30, 30, 6, HOVER);
        text(p, cx + ww - 17, y + 17, "\xC3\x97", 17, 0, DIM, FR_ALIGN_CENTER);
        cx += ww + 8;
    }
    if (!i)
        text(p, x, y + 14, tr(u, "Список пуст.", "The list is empty."), 14, 0, DIM, FR_ALIGN_LEFT);
    y += 50;
    button(p, ID(K_DO, FR_DO_OPENEXC), x, y, tr(u, "Открыть файл исключений", "Open the exceptions file"), 0);
    return y + 36;
}

static float page_general(Pen *p, float x, float y, float w)
{
    FrUi *u = p->u;
    int mac = has(u, FR_ON_MAC), on = u->host->get(FR_UPD);
    if (has(u, 1u << FR_START))
        y = option(p, x, y, w, FR_START, mac ? tr(u, "Запускать при входе в систему", "Open at login")
                                             : tr(u, "Запускать вместе с Windows", "Start with Windows"),
                   tr(u, "FastRevers работает сразу после входа", "FastRevers works right after you sign in"), 1);
    if (has(u, 1u << FR_UPD))
        y = option(p, x, y, w, FR_UPD, tr(u, "Проверять обновления", "Check for updates"),
                   tr(u, "Раз в 12 часов. Набранный текст никуда не отправляется",
                      "Every 12 hours. Nothing you type is sent anywhere"), 1);
    if (has(u, 1u << FR_UPDAUTO))
        y = option(p, x, y, w, FR_UPDAUTO, tr(u, "Устанавливать обновления автоматически", "Install updates automatically"),
                   tr(u, "Новая версия ставится сама", "A new version is installed by itself"), on);
    if (has(u, FR_HAS_CHECKNOW)) {
        button(p, ID(K_DO, FR_DO_CHECKNOW), x, y + 12, tr(u, "Проверить сейчас", "Check now"), 0);
        y += 48;
    }
    if (!has(u, 1u << FR_UPD)) {
        text(p, x, y + 24, tr(u, "Обновления приходят из Microsoft Store.", "Updates come from the Microsoft Store."), 13, 0, DIM, FR_ALIGN_LEFT);
        y += 40;
    }
    return y;
}

static float page_about(Pen *p, float x, float y, float w)
{
    FrUi *u = p->u;
    (void)w;
    text(p, x, y + 14, tr(u, "Переключатель раскладки. Бесплатный, с открытым кодом (MIT).",
                          "Keyboard layout switcher. Free and open source (MIT)."), 15, 0, INK, FR_ALIGN_LEFT);
    text(p, x, y + 38, tr(u, "Автор: U-Said", "By U-Said"), 13, 0, DIM, FR_ALIGN_LEFT);
    y += 62;
    x += button(p, ID(K_DO, FR_DO_DONATE), x, y, tr(u, "Поддержать проект", "Support the project"), 1) + 10;
    x += button(p, ID(K_DO, FR_DO_PRIVACY), x, y, tr(u, "Конфиденциальность", "Privacy"), 0) + 10;
    button(p, ID(K_DO, FR_DO_SITE), x, y, "fastrevers.com", 0);
    return y + 36;
}

static const char *tab_name(const FrUi *u, int i)
{
    static const char *const ru[] = {"Исправление", "Клавиши", "Исключения", "Запуск и обновления", "О программе"};
    static const char *const en[] = {"Fixing", "Keys", "Exceptions", "Startup and updates", "About"};
    if (i == FR_TAB_GENERAL && !has(u, 1u << FR_START))
        return tr(u, "Обновления", "Updates");
    if (i == FR_TAB_GENERAL && !has(u, 1u << FR_UPD))
        return tr(u, "Запуск", "Startup");
    return u->host->ru ? ru[i] : en[i];
}

static int draw(FrUi *u, const FrDraw *d, float w, float h)
{
    Pen pen = {u, d, 0, h, 0}, *p = &pen;
    int moving = 0;
    char v[40];
    float x = NAV_W + PAD, pw = w - NAV_W - 2 * PAD, y;
    u->count = 0;
    d->clip(d->ctx, 0, 0, -1, 0);
    rect(p, 0, 0, w, h, 0, BG);
    rect(p, 0, 0, NAV_W, h, 0, SIDE);
    for (int i = 0; i < FR_TAB_COUNT; i++) {
        float ny = 12 + i * 46.f;
        int over = item(p, ID(K_NAV, i), 8, ny, NAV_W - 16, 42, 7);
        if (u->tab == i || over)
            rect(p, 8, ny, NAV_W - 16, 42, 7, u->tab == i ? ACC : ROW);
        text(p, 22, ny + 21, tab_name(u, i), 15, u->tab == i, u->tab == i ? ON : INK, FR_ALIGN_LEFT);
    }
    snprintf(v, sizeof v, "FastRevers %s", u->host->version);
    text(p, 22, h - 22, v, 13, 0, DIM, FR_ALIGN_LEFT);

    clip_to(p, NAV_W, 0, w - NAV_W, h);
    y = 16 - u->scroll;
    text(p, x, y + 14, tab_name(u, u->tab), 22, 1, INK, FR_ALIGN_LEFT);
    y += 40;
    switch (u->tab) {
    case FR_TAB_FIX:
        y = board(p, x, y, pw, &moving);
        for (int i = 0; i < NFIX; i++)
            if (has(u, 1u << kFix[i].opt)) {
                const char *name = tr(u, kFix[i].ru, kFix[i].en), *sub = tr(u, kFix[i].ru2, kFix[i].en2);
                if (kFix[i].opt == FR_BACKUNDO && has(u, FR_ON_MAC)) {
                    name = tr(u, "Отмена клавишей Delete", "Undo with Delete");
                    sub = tr(u, "Delete сразу после исправления возвращает слово", "Delete right after a fix brings the word back");
                }
                y = option(p, x, y, pw, kFix[i].opt, name, sub, 1);
            }
        y = defaults_row(p, x, y);
        break;
    case FR_TAB_KEYS:
        y = page_keys(p, x, board(p, x, y, pw, &moving), pw);
        break;
    case FR_TAB_EXC:
        y = page_exceptions(p, x, y, pw);
        break;
    case FR_TAB_GENERAL:
        y = page_general(p, x, y, pw);
        break;
    case FR_TAB_ABOUT:
        y = page_about(p, x, board(p, x, y, pw, &moving), pw);
        break;
    }
    u->content = y + u->scroll + 16;
    if (u->content > h) {  /* how far it is scrolled */
        float k = h / u->content;
        rect(p, w - 8, u->scroll * k + 2, 4, h * k - 4, 2, EDGE);
    }
    d->clip(d->ctx, 0, 0, -1, 0);
    return moving;
}

static int clamp_scroll(FrUi *u)
{
    float max = u->content - u->h, was = u->scroll;
    if (u->scroll > max) u->scroll = max;
    if (u->scroll < 0) u->scroll = 0;
    return u->scroll != was;
}

int fr_ui_draw(FrUi *u, const FrDraw *d, float w, float h, double now)
{
    u->now = now;
    u->w = w;
    u->h = h;
    int moving = draw(u, d, w, h);
    if (clamp_scroll(u))
        moving = draw(u, d, w, h);
    return moving;
}

/* ------------------------------------------------------------------ clicks and keys */
void fr_ui_open(FrUi *u, const FrHost *host, int tab, double now)
{
    memset(u, 0, sizeof *u);
    u->host = host;
    u->hover = -1;
    u->recording = -1;
    u->then_at = -1;
    u->now = now;
    u->w = FR_UI_W;
    u->h = FR_UI_H;
    for (int i = 0; i < 6; i++)
        u->start[i] = -1;
    exc_load(u);
    u->focus = ID(K_NAV, tab);
    show_tab(u, tab);
}

void fr_ui_close(FrUi *u)
{
    free(u->exc);
    u->exc = NULL;
    u->exc_len = 0;
}

void fr_ui_reload(FrUi *u) { exc_load(u); }

static const FrItem *find(const FrUi *u, int id)
{
    for (int i = 0; i < u->count; i++)
        if (u->items[i].id == id)
            return &u->items[i];
    return NULL;
}

static void restore(FrUi *u)
{
    if (u->tab == FR_TAB_FIX) {
        static const int def[NFIX] = {1, 1, 0, 1, 0};
        for (int i = 0; i < NFIX; i++)
            if (has(u, 1u << kFix[i].opt) && u->host->get(kFix[i].opt) != def[i])
                u->host->set(kFix[i].opt, def[i]);
        demo_opt(u, 0);
    } else if (u->tab == FR_TAB_KEYS && u->host->defaults) {
        u->host->defaults(u->tab);
        demo_hotkey(u, 0);
    }
}

static void press(FrUi *u, int id)
{
    int n = NUM(id);
    if (KIND(id) != K_HK)
        u->recording = -1;
    switch (KIND(id)) {
    case K_NAV: show_tab(u, n); break;
    case K_OPT:
        u->host->set(n, !u->host->get(n));
        for (int i = 0; i < NFIX; i++)
            if (kFix[i].opt == n && u->tab == FR_TAB_FIX)
                demo_opt(u, i);
        break;
    case K_HK: u->recording = u->recording == n ? -1 : n; break;
    case K_HKX:
        u->host->hk_clear(n);
        demo_hotkey(u, n);
        break;
    case K_SWK: u->host->swk_set(n); break;
    case K_DEFAULTS: restore(u); break;
    case K_DO: u->host->act(n); break;
    case K_ADD:
        exc_add(u);
        u->focus = ID(K_FIELD, 0);
        break;
    case K_WORD: exc_remove(u, n); break;
    }
}

static int at(const FrUi *u, float x, float y)
{
    for (int i = u->count - 1; i >= 0; i--) {
        const FrItem *t = &u->items[i];
        float px = 0, py = 0;
        if (KIND(t->id) == K_OPT) {  /* the whole line of a switch works */
            px = 1e4f;
            py = 14;
            if (x < NAV_W)
                continue;
        }
        if (x >= t->x - px && x < t->x + t->w + px && y >= t->y - py && y < t->y + t->h + py)
            return t->id;
    }
    return -1;
}

void fr_ui_click(FrUi *u, float x, float y)
{
    int id = at(u, x, y);
    u->keyboard = 0;
    if (id < 0) {
        u->recording = -1;
        u->focus = -1;
        return;
    }
    u->focus = id;
    press(u, id);
}

int fr_ui_hover(FrUi *u, float x, float y)
{
    int id = at(u, x, y), was = u->hover;
    u->hover = id;
    return id != was;
}

void fr_ui_wheel(FrUi *u, float dy)
{
    u->scroll += dy;
    clamp_scroll(u);
}

static void move_focus(FrUi *u, int step)
{
    int i;
    if (!u->count)
        return;
    for (i = 0; i < u->count && u->items[i].id != u->focus; i++) {}
    i = i == u->count ? (step > 0 ? 0 : u->count - 1) : (i + step + u->count) % u->count;
    u->focus = u->items[i].id;
    u->recording = -1;
    const FrItem *t = &u->items[i];
    if (KIND(t->id) != K_NAV) {
        if (t->y < 10) u->scroll += t->y - 10;
        if (t->y + t->h > u->h - 10) u->scroll += t->y + t->h - (u->h - 10);
        clamp_scroll(u);
    }
}

int fr_ui_key(FrUi *u, int key)
{
    int field = u->focus == ID(K_FIELD, 0);
    if (key == FR_KEY_BACKSPACE) {
        size_t n = strlen(u->edit);
        if (field && n) {
            do n--; while (n && ((unsigned char)u->edit[n] & 0xC0) == 0x80);
            u->edit[n] = 0;
        }
        return 0;
    }
    if (key == FR_KEY_ESC) {
        if (u->recording < 0)
            return 1;
        u->recording = -1;
        return 0;
    }
    if (key == FR_KEY_SPACE && field) {
        fr_ui_text(u, " ");
        return 0;
    }
    u->keyboard = 1;
    switch (key) {
    case FR_KEY_TAB: move_focus(u, 1); break;
    case FR_KEY_BACKTAB: move_focus(u, -1); break;
    case FR_KEY_UP:
    case FR_KEY_DOWN:
        if (KIND(u->focus) == K_NAV) {
            int t = (u->tab + (key == FR_KEY_DOWN ? 1 : FR_TAB_COUNT - 1)) % FR_TAB_COUNT;
            u->focus = ID(K_NAV, t);
            show_tab(u, t);
        } else {
            move_focus(u, key == FR_KEY_DOWN ? 1 : -1);
        }
        break;
    case FR_KEY_LEFT: if (!field) move_focus(u, -1); break;
    case FR_KEY_RIGHT: if (!field) move_focus(u, 1); break;
    case FR_KEY_ENTER:
        if (field) {
            exc_add(u);
            break;
        }
        /* fall through */
    case FR_KEY_SPACE:
        if (find(u, u->focus))
            press(u, u->focus);
        break;
    }
    return 0;
}

void fr_ui_text(FrUi *u, const char *s)
{
    if (u->focus != ID(K_FIELD, 0))
        return;
    size_t n = strlen(u->edit);
    while (*s) {
        size_t k = char_len(s);
        if ((unsigned char)*s >= 0x20 && *s != 0x7F && n + k < sizeof u->edit) {
            memcpy(u->edit + n, s, k);
            n += k;
        }
        s += k;
    }
    u->edit[n] = 0;
}

void fr_ui_recorded(FrUi *u)
{
    int i = u->recording;
    u->recording = -1;
    if (i >= 0)
        demo_hotkey(u, i);
}

/* ------------------------------------------------------------------ self-test */
static struct { int opt[FR_OPT_COUNT], swk, act; char hk[FR_HOTKEYS][32]; char file[1024]; size_t len; } t_;
static int t_get(int o) { return t_.opt[o]; }
static void t_set(int o, int v) { t_.opt[o] = v; }
static void t_act(int a) { t_.act = a; }
static char *t_read(size_t *n)
{
    char *p = (char *)malloc(t_.len + 1);
    if (p) memcpy(p, t_.file, t_.len);
    *n = t_.len;
    return p;
}
static void t_write(const char *d, size_t n)
{
    if (n < sizeof t_.file) {
        memcpy(t_.file, d, n);
        t_.file[t_.len = n] = 0;
    }
}
static void t_name(int i, char *b, size_t cap) { snprintf(b, cap, "%s", t_.hk[i]); }
static void t_clear(int i) { t_.hk[i][0] = 0; }
static int t_swk(void) { return t_.swk; }
static void t_swkset(int v) { t_.swk = v; }
static void t_def(int tab) { (void)tab; t_.swk = 0; strcpy(t_.hk[0], "Pause"); }
static float t_max;  /* the rightmost point drawn */
static void t_rect(void *c, float x, float y, float w, float h, float r, int k, uint32_t rgb)
{
    (void)c; (void)y; (void)h; (void)r; (void)k; (void)rgb;
    if (x + w > t_max) t_max = x + w;
}
static float t_width(void *c, const char *s, float size, int bold)
{
    float n = 0;
    (void)c; (void)bold;
    for (; *s; s += char_len(s)) n += size * 0.56f;
    return n;
}
static void t_text(void *c, float x, float y, const char *s, float size, int bold, uint32_t rgb, int align)
{
    float w = t_width(c, s, size, bold);
    (void)y; (void)rgb;
    x += align == FR_ALIGN_LEFT ? w : align == FR_ALIGN_CENTER ? w / 2 : 0;
    if (x > t_max) t_max = x;
}
static void t_clip(void *c, float x, float y, float w, float h) { (void)c; (void)x; (void)y; (void)w; (void)h; }

int fr_ui_selftest(void)
{
    static FrUi u;
    int bad = 0;
    FrDraw d = {NULL, t_rect, t_text, t_width, t_clip};
    FrHost h = {0x1FF | FR_HAS_HOTKEYS | FR_HAS_CHECKNOW, 1, 0, "2.6.2", t_get, t_set, t_act, t_read, t_write, t_name,
                t_clear, t_swk, t_swkset, t_def};
#define DRAW(t) fr_ui_draw(&u, &d, FR_UI_W, FR_UI_H, t)
#define CHECK(c) do { if (!(c)) { bad++; printf("FAIL settings window: %s\n", #c); } } while (0)
#define HIT(id) do { const FrItem *i_ = find(&u, id); CHECK(i_ != NULL); if (i_) fr_ui_click(&u, i_->x + 3, i_->y + 3); } while (0)
    memset(&t_, 0, sizeof t_);
    t_.opt[FR_AUTO] = t_.opt[FR_UPD] = 1;
    t_write("# note\r\nnginx\r\n@code\r\n", 22);
    for (h.ru = 0; h.ru < 2; h.ru++) {
        static const unsigned sets[] = {0x1FF | FR_HAS_HOTKEYS | FR_HAS_CHECKNOW, 0x1FF | FR_HAS_CHECKNOW | FR_ON_MAC,
                                        0x18F | FR_HAS_CHECKNOW, 0x05F | FR_HAS_HOTKEYS};
        for (int s = 0; s < 4; s++)
            for (int t = 0; t < FR_TAB_COUNT; t++) {  /* every page of every system fits */
                h.has = sets[s];
                fr_ui_open(&u, &h, t, 0);
                t_max = 0;
                DRAW(0);
                CHECK(t_max <= FR_UI_W);
                CHECK(u.content <= FR_UI_H);
                fr_ui_close(&u);
            }
    }
    h.ru = 1;
    h.has = 0x1FF | FR_HAS_HOTKEYS | FR_HAS_CHECKNOW;
    fr_ui_open(&u, &h, FR_TAB_FIX, 0);
    CHECK(DRAW(0) == 1);
    CHECK(DRAW(600) == 1 && !strcmp(u.cur[0], "g"));
    DRAW(950);
    CHECK(DRAW(2000) == 0 && !strcmp(u.cur[0], "п") && u.cur_fix[5] == 1);
    HIT(ID(K_OPT, FR_AUTO));
    CHECK(t_.opt[FR_AUTO] == 0 && u.then_at < 0);
    fr_ui_click(&u, NAV_W + 40, find(&u, ID(K_OPT, FR_SOUND))->y);
    CHECK(t_.opt[FR_SOUND] == 1);
    HIT(ID(K_DEFAULTS, 0));
    CHECK(t_.opt[FR_AUTO] == 1 && t_.opt[FR_SOUND] == 0 && t_.opt[FR_TWOCAPS] == 1);
    HIT(ID(K_NAV, FR_TAB_KEYS));
    DRAW(3000);
    HIT(ID(K_HK, 1));
    CHECK(u.recording == 1 && fr_ui_key(&u, FR_KEY_ESC) == 0 && u.recording == -1);
    HIT(ID(K_HK, 1));
    strcpy(t_.hk[1], "Ctrl + T");
    fr_ui_recorded(&u);
    CHECK(u.recording == -1);
    HIT(ID(K_HKX, 1));
    CHECK(!t_.hk[1][0]);
    HIT(ID(K_SWK, 2));
    CHECK(t_.swk == 2);
    HIT(ID(K_NAV, FR_TAB_EXC));
    DRAW(4000);
    HIT(ID(K_FIELD, 0));
    fr_ui_text(&u, "впнn");
    fr_ui_key(&u, FR_KEY_BACKSPACE);
    fr_ui_key(&u, FR_KEY_ENTER);
    CHECK(!strcmp(t_.file, "# note\r\nnginx\r\n@code\r\nвпн\r\n"));
    fr_ui_text(&u, "nginx");
    fr_ui_key(&u, FR_KEY_ENTER);
    CHECK(!strcmp(t_.file, "# note\r\nnginx\r\n@code\r\nвпн\r\n"));
    DRAW(4100);
    HIT(ID(K_WORD, 0));
    CHECK(!strcmp(t_.file, "# note\r\n@code\r\nвпн\r\n"));
    HIT(ID(K_NAV, FR_TAB_GENERAL));
    DRAW(5000);
    HIT(ID(K_OPT, FR_UPD));
    DRAW(5010);
    CHECK(!t_.opt[FR_UPD] && !find(&u, ID(K_OPT, FR_UPDAUTO)));
    HIT(ID(K_NAV, FR_TAB_ABOUT));
    DRAW(6000);
    HIT(ID(K_DO, FR_DO_DONATE));
    CHECK(t_.act == FR_DO_DONATE);
    for (int i = 0; i < 40; i++)
        fr_ui_key(&u, FR_KEY_TAB);
    CHECK(find(&u, u.focus) != NULL && fr_ui_key(&u, FR_KEY_ESC) == 1);
    fr_ui_close(&u);
    printf("settings window: %d failed\n", bad);
    return bad;
}
