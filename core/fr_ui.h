/* FastRevers: the settings window, shared by the Windows, macOS and Linux programs. Plain C11, no dependencies.
 * This part knows what the window shows, where, and what a click or a key does. The program around it only opens
 * a window, draws rectangles and text (FrDraw) and keeps the settings (FrHost). Text is UTF-8, sizes are in
 * logical pixels (1/96 inch). */
#ifndef FR_UI_INCLUDED
#define FR_UI_INCLUDED

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { FR_UI_W = 860, FR_UI_H = 560 };
enum { FR_TAB_FIX, FR_TAB_KEYS, FR_TAB_EXC, FR_TAB_GENERAL, FR_TAB_ABOUT, FR_TAB_COUNT };

/* Settings with an on/off switch. */
enum { FR_AUTO, FR_SHIFT, FR_BACKUNDO, FR_TWOCAPS, FR_SOUND, FR_RCMD, FR_START, FR_UPD, FR_UPDAUTO, FR_OPT_COUNT };
/* What this program has: bit (1 << FR_xxx) for every switch above, and: */
enum { FR_HAS_HOTKEYS = 1 << 16, FR_HAS_CHECKNOW = 1 << 17, FR_ON_MAC = 1 << 18 };
/* What a button asks the program to do. */
enum { FR_DO_CHECKNOW, FR_DO_OPENEXC, FR_DO_DONATE, FR_DO_PRIVACY, FR_DO_SITE };
enum { FR_ALIGN_LEFT, FR_ALIGN_CENTER, FR_ALIGN_RIGHT };
enum { FR_ROUND_TOP = 1, FR_ROUND_BOTTOM = 2, FR_ROUND_ALL = 3 };
enum { FR_KEY_TAB, FR_KEY_BACKTAB, FR_KEY_ENTER, FR_KEY_SPACE, FR_KEY_ESC, FR_KEY_UP, FR_KEY_DOWN, FR_KEY_LEFT,
       FR_KEY_RIGHT, FR_KEY_BACKSPACE };
enum { FR_HOTKEYS = 4 };  /* last word, selection, case, transliteration */

typedef struct {
    void *ctx;
    void (*rect)(void *ctx, float x, float y, float w, float h, float radius, int corners, uint32_t rgb);
    void (*text)(void *ctx, float x, float y_center, const char *s, float size, int bold, uint32_t rgb, int align);
    float (*width)(void *ctx, const char *s, float size, int bold);
    void (*clip)(void *ctx, float x, float y, float w, float h);  /* w < 0: no clipping */
} FrDraw;

typedef struct {
    unsigned has;    /* FR_HAS_* and 1 << FR_AUTO ... */
    int ru;          /* Russian or English */
    int calm;        /* no animation (the system's setting) */
    const char *version;
    int (*get)(int opt);
    void (*set)(int opt, int on);
    void (*act)(int what);
    char *(*exc_read)(size_t *len);                   /* exceptions.txt, malloc'ed; NULL if there is none */
    void (*exc_write)(const char *data, size_t len);  /* replaces the file and loads it */
    /* only with FR_HAS_HOTKEYS */
    void (*hk_name)(int i, char *buf, size_t cap);    /* "" for none */
    void (*hk_clear)(int i);
    int (*swk_get)(void);                             /* the key that switches the layout: 0 none, 1 Caps Lock, 2 right Ctrl */
    void (*swk_set)(int v);
    void (*defaults)(int tab);                        /* default hotkeys; the switches are reset by this module */
} FrHost;

typedef struct { int id; float x, y, w, h; } FrItem;

typedef struct {
    const FrHost *host;
    float w, h, scroll, content;
    int tab, focus, keyboard, hover, recording;  /* recording: the hotkey being pressed, -1 for none */
    FrItem items[600];
    int count;
    char edit[164];
    char *exc;               /* exceptions.txt as it is on the disk */
    size_t exc_len;
    char cur[6][5], next[6][5];
    int cur_fix[6], next_fix[6];
    double start[6];         /* when a card begins to turn, ms; < 0: it stands still */
    char then[6][5];         /* the word that comes after the first one */
    double then_at;
    char caption[200];
    double now;
} FrUi;

void fr_ui_open(FrUi *ui, const FrHost *host, int tab, double now_ms);
void fr_ui_close(FrUi *ui);
/* Draws everything. Returns 1 while something moves: draw again in about 16 ms. */
int fr_ui_draw(FrUi *ui, const FrDraw *d, float w, float h, double now_ms);
void fr_ui_click(FrUi *ui, float x, float y);
int fr_ui_hover(FrUi *ui, float x, float y);          /* 1: draw again */
void fr_ui_wheel(FrUi *ui, float dy);                 /* > 0: down */
int fr_ui_key(FrUi *ui, int key);                     /* 1: close the window */
void fr_ui_text(FrUi *ui, const char *utf8);          /* typed or pasted text */
void fr_ui_recorded(FrUi *ui);                        /* the program has set the hotkey ui->recording */
void fr_ui_reload(FrUi *ui);                          /* the settings or exceptions.txt changed outside */
/* Clicks through a scripted session on made-up settings. Returns the number of failed checks. */
int fr_ui_selftest(void);

#ifdef __cplusplus
}
#endif
#endif
