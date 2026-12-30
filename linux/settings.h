/* fastrevers --settings: the settings window for Linux. Included by agent.c.
 *
 * It is a separate process: the helper itself stays small, and whatever happens to the window (its program is
 * killed, the X server drops it) FastRevers keeps working. The window writes settings.ini and exceptions.txt and
 * tells the helper with SIGUSR1 (read them again) or SIGUSR2 (check for updates now).
 * Xlib and cairo are loaded at run time, as everything else here; under Wayland the window runs through XWayland.
 * core/fr_ui.c decides what is shown and what a click does. */
#include <locale.h>

#include "fr_ui.h"

enum { FR_NO_WINDOW = 3 };  /* exit code: no display or no libraries; the helper then opens the settings file */

/* The parts of Xlib's structures that are used, declared here for the same reason as sd-bus in agent.c. */
typedef struct { int type; unsigned long serial; int send; void *dpy; unsigned long win; } XAny_;
typedef struct { XAny_ a; unsigned long root, sub, time; int x, y, xr, yr; unsigned state, code; int same; } XKey_;
typedef struct { XAny_ a; int x, y, w, h, count; } XExpose_;
typedef struct { int type; unsigned long serial; int send; void *dpy; unsigned long event, win; int x, y, w, h; } XConf_;
typedef struct { XAny_ a; unsigned long msg; int fmt; long l[5]; } XClient_;
typedef struct { int type; unsigned long serial; int send; void *dpy; unsigned long req, sel, target, prop, time; } XSel_;
typedef union { int type; XAny_ any; XKey_ key; XExpose_ expose; XConf_ conf; XClient_ client; XSel_ sel; long pad[24]; } XEv_;
typedef struct { long flags; int x, y, w, h, minw, minh, maxw, maxh, wi, hi, ax, ay, bx, by, basew, baseh, grav; } XHints_;

#define XFN(X)                                                                                                        \
    X(XOpenDisplay, void *, (const char *))                                                                           \
    X(XCloseDisplay, int, (void *))                                                                                   \
    X(XDefaultScreen, int, (void *))                                                                                  \
    X(XDefaultRootWindow, unsigned long, (void *))                                                                    \
    X(XDefaultVisual, void *, (void *, int))                                                                          \
    X(XDisplayWidth, int, (void *, int))                                                                              \
    X(XDisplayHeight, int, (void *, int))                                                                             \
    X(XCreateSimpleWindow, unsigned long, (void *, unsigned long, int, int, unsigned, unsigned, unsigned,             \
                                           unsigned long, unsigned long))                                             \
    X(XSelectInput, int, (void *, unsigned long, long))                                                               \
    X(XMapRaised, int, (void *, unsigned long))                                                                       \
    X(XRaiseWindow, int, (void *, unsigned long))                                                                     \
    X(XStoreName, int, (void *, unsigned long, const char *))                                                         \
    X(XSetClassHint, int, (void *, unsigned long, XClassHint *))                                                      \
    X(XSetWMNormalHints, void, (void *, unsigned long, XHints_ *))                                                    \
    X(XSetWMProtocols, int, (void *, unsigned long, unsigned long *, int))                                            \
    X(XChangeProperty, int, (void *, unsigned long, unsigned long, unsigned long, int, int, const void *, int))       \
    X(XGetWindowProperty, int, (void *, unsigned long, unsigned long, long, long, int, unsigned long,                 \
                                unsigned long *, int *, unsigned long *, unsigned long *, unsigned char **))          \
    X(XInternAtom, unsigned long, (void *, const char *, int))                                                        \
    X(XSendEvent, int, (void *, unsigned long, int, long, XEv_ *))                                                    \
    X(XConvertSelection, int, (void *, unsigned long, unsigned long, unsigned long, unsigned long, unsigned long))    \
    X(XPending, int, (void *))                                                                                        \
    X(XNextEvent, int, (void *, XEv_ *))                                                                              \
    X(XFilterEvent, int, (XEv_ *, unsigned long))                                                                     \
    X(XConnectionNumber, int, (void *))                                                                               \
    X(XFlush, int, (void *))                                                                                          \
    X(XFree, int, (void *))                                                                                           \
    X(XGetDefault, char *, (void *, const char *, const char *))                                                      \
    X(XLookupString, int, (XKey_ *, char *, int, unsigned long *, void *))                                            \
    X(XSetLocaleModifiers, char *, (const char *))                                                                    \
    X(XOpenIM, void *, (void *, void *, char *, char *))                                                              \
    X(XCreateIC, void *, (void *, ...))                                                                               \
    X(XSetICFocus, void, (void *))                                                                                    \
    X(Xutf8LookupString, int, (void *, XKey_ *, char *, int, unsigned long *, int *))
typedef struct { double asc, desc, height, maxx, maxy; } CFont_;
typedef struct { double xb, yb, w, h, xa, ya; } CText_;
#define CFN(X)                                                                                                        \
    X(cairo_image_surface_create, void *, (int, int, int))                                                            \
    X(cairo_surface_write_to_png, int, (void *, const char *))                                                        \
    X(cairo_surface_destroy, void, (void *))                                                                          \
    X(cairo_create, void *, (void *))                                                                                 \
    X(cairo_destroy, void, (void *))                                                                                  \
    X(cairo_scale, void, (void *, double, double))                                                                    \
    X(cairo_save, void, (void *))                                                                                     \
    X(cairo_restore, void, (void *))                                                                                  \
    X(cairo_set_source_rgb, void, (void *, double, double, double))                                                   \
    X(cairo_rectangle, void, (void *, double, double, double, double))                                                \
    X(cairo_new_path, void, (void *))                                                                                 \
    X(cairo_line_to, void, (void *, double, double))                                                                  \
    X(cairo_arc, void, (void *, double, double, double, double, double))                                              \
    X(cairo_close_path, void, (void *))                                                                               \
    X(cairo_fill, void, (void *))                                                                                     \
    X(cairo_paint, void, (void *))                                                                                    \
    X(cairo_clip, void, (void *))                                                                                     \
    X(cairo_reset_clip, void, (void *))                                                                               \
    X(cairo_push_group, void, (void *))                                                                               \
    X(cairo_pop_group_to_source, void, (void *))                                                                      \
    X(cairo_move_to, void, (void *, double, double))                                                                  \
    X(cairo_select_font_face, void, (void *, const char *, int, int))                                                 \
    X(cairo_set_font_size, void, (void *, double))                                                                    \
    X(cairo_font_extents, void, (void *, CFont_ *))                                                                   \
    X(cairo_text_extents, void, (void *, const char *, CText_ *))                                                     \
    X(cairo_show_text, void, (void *, const char *))
static struct {
#define F(n, r, a) r (*n) a;
    XFN(F) CFN(F)
#undef F
    void *(*xlib_surface)(void *, unsigned long, void *, int, int);
    void (*xlib_size)(void *, int, int);
} W;

/* Pango finds a letter in another font when the main one lacks it. It comes with every desktop, but the window
 * can do without it. */
#define PFN(X)                                                                                                        \
    X(pango_cairo_create_layout, void *, (void *))                                                                    \
    X(pango_cairo_show_layout, void, (void *, void *))                                                                \
    X(pango_layout_set_text, void, (void *, const char *, int))                                                       \
    X(pango_layout_set_font_description, void, (void *, const void *))                                                \
    X(pango_layout_get_size, void, (void *, int *, int *))                                                            \
    X(pango_font_description_new, void *, (void))                                                                     \
    X(pango_font_description_free, void, (void *))                                                                    \
    X(pango_font_description_set_family, void, (void *, const char *))                                                \
    X(pango_font_description_set_weight, void, (void *, int))                                                         \
    X(pango_font_description_set_absolute_size, void, (void *, double))                                               \
    X(g_object_unref, void, (void *))
static struct {
#define F(n, r, a) r (*n) a;
    PFN(F)
#undef F
} P;
static int g_pango;

static void ui_load_pango(void)
{
    void *p = dlopen("libpangocairo-1.0.so.0", RTLD_NOW);  /* brings libpango and libgobject with it */
    if (!p)
        return;
#define F(n, r, a) if (!(P.n = (__typeof__(P.n))dlsym(p, #n))) return;
    PFN(F)
#undef F
    g_pango = 1;
}

static int ui_load(int window)
{
    void *c = dlopen("libcairo.so.2", RTLD_NOW), *x = window ? dlopen("libX11.so.6", RTLD_NOW) : NULL;
    if (!c || (window && !x))
        return 0;
#define F(n, r, a) if (!(W.n = (__typeof__(W.n))dlsym(c, #n))) return 0;
    CFN(F)
#undef F
    ui_load_pango();
    if (!window)
        return 1;
#define F(n, r, a) if (!(W.n = (__typeof__(W.n))dlsym(x, #n))) return 0;
    XFN(F)
#undef F
    W.xlib_surface = (__typeof__(W.xlib_surface))dlsym(c, "cairo_xlib_surface_create");
    W.xlib_size = (__typeof__(W.xlib_size))dlsym(c, "cairo_xlib_surface_set_size");
    return W.xlib_surface && W.xlib_size;
}

/* ---- drawing */
static void ui_color(void *c, uint32_t rgb)
{
    W.cairo_set_source_rgb(c, ((rgb >> 16) & 255) / 255.0, ((rgb >> 8) & 255) / 255.0, (rgb & 255) / 255.0);
}

static void ui_rect(void *c, float x, float y, float w, float h, float r, int corners, uint32_t rgb)
{
    const double q = 1.5707963267948966;
    if (w <= 0 || h <= 0)
        return;
    float lim = corners == FR_ROUND_ALL ? (w < h ? w : h) / 2 : w / 2 < h ? w / 2 : h;
    if (r > lim)
        r = lim;
    double t = corners & FR_ROUND_TOP ? r : 0, b = corners & FR_ROUND_BOTTOM ? r : 0;
    ui_color(c, rgb);
    W.cairo_new_path(c);
    if (r <= 0) {
        W.cairo_rectangle(c, x, y, w, h);
    } else {
        if (t > 0) {
            W.cairo_arc(c, x + t, y + t, t, 2 * q, 3 * q);
            W.cairo_arc(c, x + w - t, y + t, t, 3 * q, 4 * q);
        } else {
            W.cairo_line_to(c, x, y);
            W.cairo_line_to(c, x + w, y);
        }
        if (b > 0) {
            W.cairo_arc(c, x + w - b, y + h - b, b, 0, q);
            W.cairo_arc(c, x + b, y + h - b, b, q, 2 * q);
        } else {
            W.cairo_line_to(c, x + w, y + h);
            W.cairo_line_to(c, x, y + h);
        }
        W.cairo_close_path(c);
    }
    W.cairo_fill(c);
}

#define UI_FONT_SCALE 0.96  /* the usual Linux fonts are a bit wider than Segoe UI */

static void *ui_layout(void *c, const char *s, float size, int bold, int *w, int *h)
{
    void *l = P.pango_cairo_create_layout(c), *d = P.pango_font_description_new();
    P.pango_font_description_set_family(d, "sans-serif");
    P.pango_font_description_set_weight(d, bold ? 700 : 400);
    P.pango_font_description_set_absolute_size(d, size * UI_FONT_SCALE * 1024);
    P.pango_layout_set_font_description(l, d);
    P.pango_font_description_free(d);
    P.pango_layout_set_text(l, s, -1);
    P.pango_layout_get_size(l, w, h);  /* in 1/1024 */
    return l;
}

/* without Pango: one font, which often has no arrow */
static const char *ui_plain(void *c, const char *s, float size, int bold, char *buf, size_t cap)
{
    const char *arrow = strstr(s, "→");
    W.cairo_select_font_face(c, "sans-serif", 0, bold != 0);
    W.cairo_set_font_size(c, size * UI_FONT_SCALE);
    if (!arrow)
        return s;
    snprintf(buf, cap, "%.*s›%s", (int)(arrow - s), s, arrow + strlen("→"));
    return buf;
}

static float ui_width(void *c, const char *s, float size, int bold)
{
    char buf[512];
    CText_ e;
    if (g_pango) {
        int w, h;
        P.g_object_unref(ui_layout(c, s, size, bold, &w, &h));
        return w / 1024.0f;
    }
    W.cairo_text_extents(c, ui_plain(c, s, size, bold, buf, sizeof buf), &e);
    return (float)e.xa;
}

static void ui_text(void *c, float x, float y, const char *s, float size, int bold, uint32_t rgb, int align)
{
    char buf[512];
    CFont_ f;
    ui_color(c, rgb);
    if (g_pango) {
        int w, h;
        void *l = ui_layout(c, s, size, bold, &w, &h);
        double tw = w / 1024.0;
        W.cairo_move_to(c, x - (align == FR_ALIGN_CENTER ? tw / 2 : align == FR_ALIGN_RIGHT ? tw : 0), y - h / 2048.0);
        P.pango_cairo_show_layout(c, l);
        P.g_object_unref(l);
        return;
    }
    float w = align == FR_ALIGN_LEFT ? 0 : ui_width(c, s, size, bold);
    s = ui_plain(c, s, size, bold, buf, sizeof buf);
    W.cairo_font_extents(c, &f);
    W.cairo_move_to(c, x - (align == FR_ALIGN_CENTER ? w / 2 : w), y + (f.asc - f.desc) / 2);
    W.cairo_show_text(c, s);
}

static void ui_clip(void *c, float x, float y, float w, float h)
{
    W.cairo_reset_clip(c);
    if (w < 0)
        return;
    W.cairo_new_path(c);
    W.cairo_rectangle(c, x, y, w, h);
    W.cairo_clip(c);
}

/* ---- settings */
static pid_t g_uiHelper;  /* the helper that opened the window; 0: started by hand */

static int ui_get(int o)
{
    switch (o) {
    case FR_AUTO: return g_auto;
    case FR_SHIFT: return g_shift;
    case FR_BACKUNDO: return g_backUndo;
    case FR_TWOCAPS: return g_twoCaps;
    case FR_UPD: return g_updOn == 1;
    case FR_UPDAUTO: return g_updAuto;
    }
    return 0;
}

static void ui_set(int o, int on)
{
    settings_load();  /* the helper may have written the time of a check */
    switch (o) {
    case FR_AUTO: g_auto = on; break;
    case FR_SHIFT: g_shift = on; break;
    case FR_BACKUNDO: g_backUndo = on; break;
    case FR_TWOCAPS: g_twoCaps = on; break;
    case FR_UPD: g_updOn = on; break;
    case FR_UPDAUTO: g_updAuto = on; break;
    }
    settings_save();
    if (g_uiHelper)
        kill(g_uiHelper, SIGUSR1);
}

static void ui_act(int what)
{
    switch (what) {
    case FR_DO_CHECKNOW:
        if (g_uiHelper)
            kill(g_uiHelper, SIGUSR2);
        break;
    case FR_DO_OPENEXC:
        exceptions_ensure();
        open_url(g_exc);
        break;
    case FR_DO_DONATE: open_url(LS_DONATE_URL); break;
    case FR_DO_PRIVACY: open_url(LS_PRIVACY_URL); break;
    case FR_DO_SITE: open_url("https://fastrevers.com"); break;
    }
}

static char *ui_exc_read(size_t *len)
{
    FILE *f = fopen(g_exc, "r");
    char *p = f ? malloc(1 << 20) : NULL;
    *len = p ? fread(p, 1, 1 << 20, f) : 0;
    if (f)
        fclose(f);
    return p;
}

static void ui_exc_write(const char *data, size_t len)
{
    char tmp[700];
    snprintf(tmp, sizeof tmp, "%s.tmp", g_exc);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return;
    size_t put = fwrite(data, 1, len, f);
    if (fclose(f) == 0 && put == len)
        rename(tmp, g_exc);
    else
        unlink(tmp);
    if (g_uiHelper)
        kill(g_uiHelper, SIGUSR1);
}

static FrHost g_uiHost = {.version = LS_VERSION, .get = ui_get, .set = ui_set, .act = ui_act, .exc_read = ui_exc_read,
                          .exc_write = ui_exc_write};
static FrUi g_ui;

static void ui_prepare(int has_auto)
{
    g_uiHost.has = 1 << FR_SHIFT | 1 << FR_BACKUNDO | 1 << FR_TWOCAPS | 1 << FR_UPD | 1 << FR_UPDAUTO;
    if (has_auto)
        g_uiHost.has |= 1 << FR_AUTO;
    if (g_uiHelper)
        g_uiHost.has |= FR_HAS_CHECKNOW;
    g_uiHost.ru = g_ru;
}

/* ---- the window */
static volatile sig_atomic_t g_uiRaise;
static void ui_on_usr1(int s) { (void)s; g_uiRaise = 1; }  /* "Settings" was chosen again */

static int settings_window(int has_auto)
{
    signal(SIGUSR1, ui_on_usr1);
    setlocale(LC_ALL, "");
    if (!ui_load(1))
        return FR_NO_WINDOW;
    void *d = W.XOpenDisplay(NULL);
    if (!d)
        return FR_NO_WINDOW;
    ui_prepare(has_auto);
    int scr = W.XDefaultScreen(d);
    unsigned long root = W.XDefaultRootWindow(d);
    const char *dpi = W.XGetDefault(d, "Xft", "dpi");
    double k = dpi ? atof(dpi) / 96 : 1;
    if (k < 1 || k > 4)
        k = 1;
    int sw = W.XDisplayWidth(d, scr), sh = W.XDisplayHeight(d, scr), w = (int)(FR_UI_W * k), h = (int)(FR_UI_H * k);
    if (h > sh - 90)
        h = sh - 90;  /* a low screen: the page scrolls */
    unsigned long win = W.XCreateSimpleWindow(d, root, (sw - w) / 2, (sh - h) / 2, (unsigned)w, (unsigned)h, 0, 0, 0x1f1f20);
    const char *title = T("FastRevers — настройки", "FastRevers settings");
    XClassHint ch = {(char *)"fastrevers", (char *)"FastRevers"};
    XHints_ sz;
    memset(&sz, 0, sizeof sz);
    sz.flags = 1 << 4 | 1 << 5;  /* PMinSize | PMaxSize: one size */
    sz.minw = sz.maxw = w;
    sz.minh = sz.maxh = h;
    unsigned long utf8 = W.XInternAtom(d, "UTF8_STRING", 0), del = W.XInternAtom(d, "WM_DELETE_WINDOW", 0),
                  protocols = W.XInternAtom(d, "WM_PROTOCOLS", 0), clip = W.XInternAtom(d, "CLIPBOARD", 0),
                  paste = W.XInternAtom(d, "FASTREVERS_PASTE", 0);
    W.XStoreName(d, win, "FastRevers");
    W.XSetClassHint(d, win, &ch);
    W.XSetWMNormalHints(d, win, &sz);
    W.XSetWMProtocols(d, win, &del, 1);
    W.XChangeProperty(d, win, W.XInternAtom(d, "_NET_WM_NAME", 0), utf8, 8, 0, title, (int)strlen(title));
    W.XChangeProperty(d, win, W.XInternAtom(d, "_GTK_THEME_VARIANT", 0), utf8, 8, 0, "dark", 4);
    W.XSelectInput(d, win, 1L | 4L | 1L << 5 | 1L << 6 | 1L << 15 | 1L << 17 | 1L << 21);
    /* KeyPress, ButtonPress, LeaveWindow, PointerMotion, Exposure, StructureNotify, FocusChange */
    void *im = NULL, *ic = NULL;
    if (W.XSetLocaleModifiers("@im=none"))
        im = W.XOpenIM(d, NULL, NULL, NULL);
    if (im)
        ic = W.XCreateIC(im, "inputStyle", 0x0408L /* no preedit, no status */, "clientWindow", win, "focusWindow", win, (void *)NULL);
    if (ic)
        W.XSetICFocus(ic);
    W.XMapRaised(d, win);
    void *surf = W.xlib_surface(d, win, W.XDefaultVisual(d, scr), w, h), *cr = W.cairo_create(surf);
    FrDraw draw = {cr, ui_rect, ui_text, ui_width, ui_clip};
    fr_ui_open(&g_ui, &g_uiHost, FR_TAB_FIX, now_ms());
    int moving = 0, dirty = 1, quit = 0;
    struct stat st;
    long long seen = 0, set = mtime_of(g_settings);
    while (!quit) {
        if (dirty || moving) {
            W.cairo_push_group(cr);
            W.cairo_save(cr);
            W.cairo_scale(cr, k, k);
            moving = fr_ui_draw(&g_ui, &draw, (float)(w / k), (float)(h / k), now_ms());
            W.cairo_restore(cr);
            W.cairo_pop_group_to_source(cr);
            W.cairo_paint(cr);
            W.XFlush(d);
            dirty = 0;
        }
        if (!W.XPending(d)) {
            struct pollfd p = {W.XConnectionNumber(d), POLLIN, 0};
            poll(&p, 1, moving ? 16 : 1000);
        }
        if (g_uiRaise) {
            g_uiRaise = 0;
            XEv_ e;
            memset(&e, 0, sizeof e);
            e.client.a.type = 33;
            e.client.a.win = win;
            e.client.msg = W.XInternAtom(d, "_NET_ACTIVE_WINDOW", 0);
            e.client.fmt = 32;
            e.client.l[0] = 2;
            W.XSendEvent(d, root, 0, 1L << 20 | 1L << 19, &e);
            W.XRaiseWindow(d, win);
            W.XFlush(d);
        }
        if (stat(g_exc, &st) == 0) {  /* a word was learnt or the file was edited */
            long long t = (long long)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
            if (seen && t != seen) {
                fr_ui_reload(&g_ui);
                dirty = 1;
            }
            seen = t;
        }
        long long now = mtime_of(g_settings);
        if (now != set) {  /* a switch in the icon menu, or our own change */
            set = now;
            settings_load();
            dirty = 1;
        }
        while (W.XPending(d) && !quit) {
            XEv_ e;
            W.XNextEvent(d, &e);
            if (W.XFilterEvent(&e, 0))
                continue;
            switch (e.type) {
            case 2: {  /* KeyPress */
                char b[64];
                unsigned long sym = 0;
                int status = 0, n = ic ? W.Xutf8LookupString(ic, &e.key, b, sizeof b - 1, &sym, &status)
                                       : W.XLookupString(&e.key, b, sizeof b - 1, &sym, NULL);
                int key = -1, ctrl = e.key.state & 4;
                b[n > 0 && n < (int)sizeof b ? n : 0] = 0;
                switch (sym) {
                case 0xff09: key = e.key.state & 1 ? FR_KEY_BACKTAB : FR_KEY_TAB; break;
                case 0xfe20: key = FR_KEY_BACKTAB; break;
                case 0xff0d: case 0xff8d: key = FR_KEY_ENTER; break;
                case 0xff1b: key = FR_KEY_ESC; break;
                case 0x20: key = FR_KEY_SPACE; break;
                case 0xff52: key = FR_KEY_UP; break;
                case 0xff54: key = FR_KEY_DOWN; break;
                case 0xff51: key = FR_KEY_LEFT; break;
                case 0xff53: key = FR_KEY_RIGHT; break;
                case 0xff08: key = FR_KEY_BACKSPACE; break;
                }
                if (ctrl && e.key.code == KEY_V + 8)
                    W.XConvertSelection(d, clip, utf8, paste, win, e.key.time);
                else if (key >= 0)
                    quit = fr_ui_key(&g_ui, key);
                else if (!ctrl && !(e.key.state & 8) && (ic || (unsigned char)b[0] < 0x80))
                    fr_ui_text(&g_ui, b);
                dirty = 1;
                break;
            }
            case 31: {  /* SelectionNotify: the text to paste */
                unsigned long type, n = 0, after;
                int fmt;
                unsigned char *data = NULL;
                if (e.sel.prop && W.XGetWindowProperty(d, win, paste, 0, 50 /* 200 bytes */, 1, 0, &type, &fmt, &n, &after, &data) == 0 && data) {
                    if (fmt == 8) {
                        for (unsigned long i = 0; i < n; i++)
                            if (data[i] == '\n' || data[i] == '\r' || data[i] == '\t')
                                data[i] = ' ';
                        if (after) {  /* cut in the middle of a letter? */
                            while (n && (data[n - 1] & 0xC0) == 0x80) n--;
                            if (n) data[n - 1] = 0;
                        }
                        fr_ui_text(&g_ui, (char *)data);
                    }
                    W.XFree(data);
                    dirty = 1;
                }
                break;
            }
            case 4:  /* ButtonPress; the key and button events have the same layout up to here */
                if (e.key.code == 1)
                    fr_ui_click(&g_ui, (float)(e.key.x / k), (float)(e.key.y / k));
                else if (e.key.code == 4 || e.key.code == 5)
                    fr_ui_wheel(&g_ui, e.key.code == 4 ? -56 : 56);
                dirty = 1;
                break;
            case 6:  /* MotionNotify */
                dirty |= fr_ui_hover(&g_ui, (float)(e.key.x / k), (float)(e.key.y / k));
                break;
            case 8:  /* LeaveNotify */
                dirty |= fr_ui_hover(&g_ui, -1, -1);
                break;
            case 12: dirty = 1; break;
            case 22:  /* ConfigureNotify: a tiling window manager gives its own size */
                if (e.conf.w != w || e.conf.h != h) {
                    w = e.conf.w;
                    h = e.conf.h;
                    W.xlib_size(surf, w, h);
                    dirty = 1;
                }
                break;
            case 33:
                quit = e.client.msg == protocols && (unsigned long)e.client.l[0] == del;
                break;
            }
        }
    }
    fr_ui_close(&g_ui);
    W.cairo_destroy(cr);
    W.cairo_surface_destroy(surf);
    W.XCloseDisplay(d);
    return 0;
}

static char *ui_sample(size_t *n)
{
    static const char text[] = "nginx\nвпн\nkubectl\nгуглдок\n@code\n";
    *n = sizeof text - 1;
    return strdup(text);
}

/* fastrevers --render-settings <folder>: pictures of every page, for checks (nothing is read or saved) */
static int settings_render(const char *dir)
{
    int bad = 0;
    if (!ui_load(0))
        return FR_NO_WINDOW;
    g_updOn = 1;
    g_uiHelper = 1;
    g_uiHost.exc_read = ui_sample;
    for (g_ru = 0; g_ru < 2; g_ru++)
        for (int tab = 0; tab <= FR_TAB_COUNT; tab++) {  /* the last picture: the board in motion */
            void *s = W.cairo_image_surface_create(1, FR_UI_W, FR_UI_H), *c = W.cairo_create(s);
            FrDraw draw = {c, ui_rect, ui_text, ui_width, ui_clip};
            const double times[] = {0, 700, 910, tab == FR_TAB_COUNT ? 1100 : 3000};
            char path[700];
            ui_prepare(1);
            fr_ui_open(&g_ui, &g_uiHost, tab % FR_TAB_COUNT, 0);
            for (int i = 0; i < 4; i++)
                fr_ui_draw(&g_ui, &draw, FR_UI_W, FR_UI_H, times[i]);
            fr_ui_close(&g_ui);
            snprintf(path, sizeof path, "%s/settings-%s-%d.png", dir, g_ru ? "ru" : "en", tab);
            bad += W.cairo_surface_write_to_png(s, path) != 0;
            W.cairo_destroy(c);
            W.cairo_surface_destroy(s);
        }
    printf("settings pictures: %d failed\n", bad);
    return bad;
}
