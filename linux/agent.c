/* fastrevers: the FastRevers session helper for Linux (runs as the user, started at login).
 *
 * It does what only the desktop session can do and the system service (fastreversd) cannot:
 *   - knows the desktop's keyboard layouts and which one is active, and switches them:
 *       KDE Plasma (D-Bus), GNOME and its relatives (their settings + the switch shortcut), any X11 desktop (XKB:
 *       Cinnamon, Xfce, MATE, LXQt, i3...), Sway (swaymsg), Hyprland (hyprctl); elsewhere only the manual fix;
 *   - shows the tray icon and its menu (StatusNotifierItem), notifications, the update question;
 *   - keeps the settings and exceptions.txt in ~/.config/fastrevers and hands them to the service.
 * It never sees keystrokes: the service only asks it which layout is active and to switch it.
 * D-Bus (libsystemd or libelogind) and Xlib are loaded at run time if present; nothing else is required.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "ls_core.h"
#include "proto.h"

#ifndef FR_PREFIX
#define FR_PREFIX "/opt/fastrevers"
#endif

static const char kVersionUrl[] = "https://fastrevers.com/version.json";
static const char kReleases[] = "https://github.com/U-Said/FastRevers/releases/latest";
static const time_t kUpdateEvery = 12 * 3600;
static const char *const kTerminals[] = {
    "gnome-terminal", "gnome-terminal-server", "org.gnome.terminal", "org.gnome.console", "kgx", "org.gnome.ptyxis",
    "ptyxis", "konsole", "org.kde.konsole", "yakuake", "xterm", "uxterm", "urxvt", "rxvt", "st", "st-256color",
    "alacritty", "org.alacritty", "kitty", "foot", "footclient", "wezterm", "org.wezfurlong.wezterm", "tilix",
    "com.gexperts.tilix", "terminator", "xfce4-terminal", "mate-terminal", "lxterminal", "qterminal", "terminology",
    "guake", "tilda", "cool-retro-term", "ghostty", "com.mitchellh.ghostty", "blackbox", "com.raggesilver.blackbox",
    "warp", "dev.warp.warp", "tabby", "hyper", "contour", "rio", "x-terminal-emulator", NULL};

/* ------------------------------------------------------------------ basics */
static int g_ru;
static const char *T(const char *ru, const char *en) { return g_ru ? ru : en; }
static char g_dir[512], g_settings[600], g_exc[600];

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

/* Runs a program (no shell) and returns its output; -1 if it could not run or ran too long. */
static int run(char *const argv[], char *out, size_t cap, int timeout_ms)
{
    int pfd[2];
    if (pipe2(pfd, O_CLOEXEC) < 0)
        return -1;
    pid_t p = fork();
    if (p < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return -1;
    }
    if (p == 0) {
        dup2(pfd[1], 1);
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) {
            dup2(nul, 0);
            dup2(nul, 2);
        }
        execvp(argv[0], argv);
        _exit(127);
    }
    close(pfd[1]);
    size_t n = 0;
    double until = now_ms() + timeout_ms;
    for (;;) {
        int left = (int)(until - now_ms());
        struct pollfd q = {pfd[0], POLLIN, 0};
        if (left <= 0 || poll(&q, 1, left) <= 0) {
            kill(p, SIGKILL);
            break;
        }
        ssize_t r = read(pfd[0], out + n, cap - 1 - n);
        if (r <= 0)
            break;
        n += (size_t)r;
        if (n >= cap - 1)
            break;
    }
    out[n] = 0;
    close(pfd[0]);
    int st = 0;
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int have(const char *prog)
{
    const char *path = getenv("PATH");
    if (!path)
        path = "/usr/local/bin:/usr/bin:/bin";
    char buf[1024];
    for (const char *p = path; *p;) {
        const char *e = strchr(p, ':');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        snprintf(buf, sizeof buf, "%.*s/%s", (int)n, p, prog);
        if (access(buf, X_OK) == 0)
            return 1;
        p += n + (e ? 1 : 0);
        if (!e)
            break;
    }
    return 0;
}

static void spawn_detached(char *const argv[])
{
    pid_t p = fork();
    if (p == 0) {
        setsid();
        if (fork() == 0) {
            int nul = open("/dev/null", O_RDWR);
            if (nul >= 0) {
                dup2(nul, 0);
                dup2(nul, 1);
                dup2(nul, 2);
            }
            execvp(argv[0], argv);
            _exit(127);
        }
        _exit(0);
    }
    if (p > 0)
        waitpid(p, NULL, 0);
}

/* Starts a program in the background (its output to a file or nowhere); the caller collects it with child_done. */
static pid_t spawn_bg(char *const argv[], const char *out_path)
{
    pid_t p = fork();
    if (p == 0) {
        int nul = open("/dev/null", O_RDWR);
        int out = out_path ? open(out_path, O_WRONLY | O_CREAT | O_TRUNC, 0600) : nul;
        if (nul >= 0) {
            dup2(nul, 0);
            dup2(nul, 2);
        }
        if (out >= 0)
            dup2(out, 1);
        execvp(argv[0], argv);
        _exit(127);
    }
    return p;
}

/* -1: still running; else the exit code (or 255 if it did not exit normally) */
static int child_done(pid_t *p)
{
    if (*p <= 0)
        return -1;
    int st = 0;
    pid_t r = waitpid(*p, &st, WNOHANG);
    if (r == 0)
        return -1;
    *p = 0;
    return r > 0 && WIFEXITED(st) ? WEXITSTATUS(st) : 255;
}

static void open_url(const char *url)
{
    char *argv[] = {"xdg-open", (char *)url, NULL};
    spawn_detached(argv);
}

/* ------------------------------------------------------------------ settings */
static int g_auto = 1, g_shift = 1, g_updOn = -1, g_updAuto = 0, g_backUndo = 0, g_twoCaps = 1;
static long g_updLast;
static char g_updShown[32];

static void settings_load(void)
{
    FILE *f = fopen(g_settings, "r");
    if (!f)
        return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char k[64], v[128];
        if (sscanf(line, " %63[^= ] = %127s", k, v) != 2)
            continue;
        if (!strcmp(k, "auto")) g_auto = atoi(v) != 0;
        else if (!strcmp(k, "double_shift")) g_shift = atoi(v) != 0;
        else if (!strcmp(k, "check_updates")) g_updOn = atoi(v);
        else if (!strcmp(k, "install_updates")) g_updAuto = atoi(v) != 0;
        else if (!strcmp(k, "backspace_undo")) g_backUndo = atoi(v) != 0;
        else if (!strcmp(k, "two_capitals")) g_twoCaps = atoi(v) != 0;
        else if (!strcmp(k, "last_check")) g_updLast = atol(v);
        else if (!strcmp(k, "update_shown")) snprintf(g_updShown, sizeof g_updShown, "%s", v);
    }
    fclose(f);
}

static void settings_save(void)
{
    char tmp[700];
    snprintf(tmp, sizeof tmp, "%s.tmp", g_settings);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return;
    fprintf(f, "# FastRevers settings\nauto = %d\ndouble_shift = %d\ncheck_updates = %d\nlast_check = %ld\n", g_auto,
            g_shift, g_updOn, g_updLast);
    fprintf(f, "install_updates = %d\nbackspace_undo = %d\ntwo_capitals = %d\n", g_updAuto, g_backUndo, g_twoCaps);
    if (g_updShown[0])
        fprintf(f, "update_shown = %s\n", g_updShown);
    fclose(f);
    rename(tmp, g_settings);
}

static long long mtime_of(const char *path)  /* nanoseconds: two changes in one second are two changes */
{
    struct stat st;
    return stat(path, &st) == 0 ? (long long)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec : 0;
}

static void exceptions_ensure(void)
{
    if (access(g_exc, F_OK) == 0)
        return;
    FILE *f = fopen(g_exc, "w");
    if (!f)
        return;
    fputs(T("# Исключения FastRevers. Одно слово в строке — оно не будет автоисправляться.\n"
            "# Строка вида @имя_программы отключает автопереключение в этой программе (например, @code).\n",
            "# FastRevers exceptions. One word per line: it will not be auto-fixed.\n"
            "# A line like @program_name turns auto-switching off in that program (for example, @code).\n"),
          f);
    fclose(f);
}

/* ------------------------------------------------------------------ connection to the service */
static int g_sock = -1;
static char g_sbuf[8192];
static size_t g_slen;

static void svc_send(const char *fmt, ...)
{
    if (g_sock < 0)
        return;
    char line[2048];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line - 1, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= (int)sizeof line - 1)
        return;
    line[n++] = '\n';
    if (send(g_sock, line, (size_t)n, MSG_NOSIGNAL) != n) {
        close(g_sock);
        g_sock = -1;
    }
}

static void svc_send_exceptions(void)
{
    svc_send("E");
    ls_exc_reset();
    for (int i = 0; kTerminals[i]; i++)
        ls_app_add_utf8(kTerminals[i]);
    FILE *f = fopen(g_exc, "r");
    if (!f)
        return;
    char line[512];
    static char data[1 << 16];
    size_t dn = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[0] == '#')
            continue;
        svc_send("W %s", line);
        size_t l = strlen(line);
        if (dn + l + 2 < sizeof data) {
            memcpy(data + dn, line, l);
            dn += l;
            data[dn++] = '\n';
        }
    }
    fclose(f);
    ls_exc_load(data, dn);  /* the helper uses the @app lines itself */
}

/* ------------------------------------------------------------------ D-Bus (libsystemd or libelogind) */
/* Declared here, not taken from <systemd/sd-bus.h>: the library is loaded at run time, so building needs no
 * development package, and a system without it still runs (without the tray icon and notifications). */
typedef struct sd_bus sd_bus;
typedef struct sd_bus_message sd_bus_message;
typedef struct sd_bus_slot sd_bus_slot;
typedef struct { const char *name, *message; int _need_free; } sd_bus_error;
#define SD_BUS_ERROR_NULL {NULL, NULL, 0}
typedef int (*sd_bus_message_handler_t)(sd_bus_message *, void *, sd_bus_error *);
#define SDB(X)                                                                                                        \
    X(sd_bus_open_user, int, (sd_bus **))                                                                             \
    X(sd_bus_call_method, int, (sd_bus *, const char *, const char *, const char *, const char *, sd_bus_error *,      \
                                sd_bus_message **, const char *, ...))                                                \
    X(sd_bus_call, int, (sd_bus *, sd_bus_message *, uint64_t, sd_bus_error *, sd_bus_message **))                    \
    X(sd_bus_message_new_method_call, int, (sd_bus *, sd_bus_message **, const char *, const char *, const char *,     \
                                            const char *))                                                            \
    X(sd_bus_message_new_method_return, int, (sd_bus_message *, sd_bus_message **))                                  \
    X(sd_bus_message_read, int, (sd_bus_message *, const char *, ...))                                                \
    X(sd_bus_message_skip, int, (sd_bus_message *, const char *))                                                     \
    X(sd_bus_message_enter_container, int, (sd_bus_message *, char, const char *))                                    \
    X(sd_bus_message_exit_container, int, (sd_bus_message *))                                                         \
    X(sd_bus_message_open_container, int, (sd_bus_message *, char, const char *))                                     \
    X(sd_bus_message_close_container, int, (sd_bus_message *))                                                        \
    X(sd_bus_message_append, int, (sd_bus_message *, const char *, ...))                                              \
    X(sd_bus_message_append_basic, int, (sd_bus_message *, char, const void *))                                       \
    X(sd_bus_message_get_member, const char *, (sd_bus_message *))                                                    \
    X(sd_bus_message_get_interface, const char *, (sd_bus_message *))                                                 \
    X(sd_bus_message_unref, sd_bus_message *, (sd_bus_message *))                                                     \
    X(sd_bus_error_free, void, (sd_bus_error *))                                                                      \
    X(sd_bus_reply_method_return, int, (sd_bus_message *, const char *, ...))                                         \
    X(sd_bus_send, int, (sd_bus *, sd_bus_message *, uint64_t *))                                                     \
    X(sd_bus_emit_signal, int, (sd_bus *, const char *, const char *, const char *, const char *, ...))               \
    X(sd_bus_add_object, int, (sd_bus *, sd_bus_slot **, const char *, sd_bus_message_handler_t, void *))             \
    X(sd_bus_match_signal, int, (sd_bus *, sd_bus_slot **, const char *, const char *, const char *, const char *,     \
                                 sd_bus_message_handler_t, void *))                                                   \
    X(sd_bus_request_name, int, (sd_bus *, const char *, uint64_t))                                                   \
    X(sd_bus_process, int, (sd_bus *, sd_bus_message **))                                                             \
    X(sd_bus_get_fd, int, (sd_bus *))                                                                                 \
    X(sd_bus_get_events, int, (sd_bus *))
static struct {
#define DECL(f, ret, args) ret(*f) args;
    SDB(DECL)
#undef DECL
} B;
static sd_bus *g_bus;

static void dbus_load(void)
{
    void *h = dlopen("libsystemd.so.0", RTLD_NOW);
    if (!h)
        h = dlopen("libelogind.so.0", RTLD_NOW);
    if (!h)
        return;
#define LOAD(f, ret, args) B.f = (ret(*) args)dlsym(h, #f); if (!B.f) return;
    SDB(LOAD)
#undef LOAD
    if (B.sd_bus_open_user(&g_bus) < 0)
        g_bus = NULL;
}

/* ------------------------------------------------------------------ layouts */
typedef struct {
    char lang[4], layout[32], variant[48], desc[96];
} Lay;
static Lay g_lay[FR_MAX_LAYOUTS];
static int g_nlay;
enum { BK_NONE, BK_KDE, BK_GNOME, BK_X11, BK_SWAY, BK_HYPR, BK_CINNAMON, BK_MANUAL };
static int g_bk;

static void svc_send_options(void)
{
    svc_send("T %d %d %d %d", g_bk == BK_MANUAL ? 0 : g_auto, g_shift, g_backUndo, g_twoCaps);
}
static int g_manualCur;  /* the manual-only mode keeps count of its own switches */

static const char *lang_of(const char *layout)
{
    static const char *const en[] = {"us", "gb", "au", "ie", "nz", "za", "ca", NULL};
    for (int i = 0; en[i]; i++)
        if (!strcmp(layout, en[i]))
            return "en";
    if (!strcmp(layout, "ru")) return "ru";
    if (!strcmp(layout, "ua")) return "uk";
    if (!strcmp(layout, "il")) return "he";
    return "xx";
}

static void lay_add(const char *layout, const char *variant, const char *desc)
{
    if (g_nlay >= FR_MAX_LAYOUTS || !layout[0])
        return;
    Lay *L = &g_lay[g_nlay++];
    snprintf(L->layout, sizeof L->layout, "%s", layout);
    snprintf(L->variant, sizeof L->variant, "%s", variant ? variant : "");
    snprintf(L->desc, sizeof L->desc, "%s", desc ? desc : "");
    snprintf(L->lang, sizeof L->lang, "%s", lang_of(L->layout));
}

/* "us,ru" + ",phonetic" -> layouts */
static void lay_from_lists(const char *layouts, const char *variants)
{
    char a[256], b[256];
    snprintf(a, sizeof a, "%s", layouts);
    snprintf(b, sizeof b, "%s", variants ? variants : "");
    char *sa = a, *sb = b;
    for (;;) {
        char *ea = strchr(sa, ','), *eb = sb ? strchr(sb, ',') : NULL;
        if (ea) *ea = 0;
        if (eb) *eb = 0;
        lay_add(sa, sb ? sb : "", NULL);
        if (!ea)
            break;
        sa = ea + 1;
        sb = eb ? eb + 1 : NULL;
    }
}

/* xkb descriptions ("English (US)", "Russian") -> layout and variant, from the xkb rules list */
static int desc_lookup(const char *desc, char *layout, size_t lc, char *variant, size_t vc)
{
    const char *files[] = {"/usr/share/X11/xkb/rules/evdev.lst", "/usr/share/X11/xkb/rules/base.lst", NULL};
    for (int fi = 0; files[fi]; fi++) {
        FILE *f = fopen(files[fi], "r");
        if (!f)
            continue;
        char line[512];
        int section = 0;  /* 1 layout, 2 variant */
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (line[0] == '!') {
                section = strstr(line, "! layout") ? 1 : strstr(line, "! variant") ? 2 : 0;
                continue;
            }
            char name[64];
            int off = 0;
            if (!section || sscanf(line, " %63s %n", name, &off) < 1)
                continue;
            const char *rest = line + off;
            if (section == 1 && !strcmp(rest, desc)) {
                snprintf(layout, lc, "%s", name);
                variant[0] = 0;
                fclose(f);
                return 1;
            }
            if (section == 2) {  /* "dvorak          us: English (Dvorak)" */
                const char *c = strstr(rest, ": ");
                if (c && !strcmp(c + 2, desc)) {
                    snprintf(layout, lc, "%.*s", (int)(c - rest), rest);
                    snprintf(variant, vc, "%s", name);
                    fclose(f);
                    return 1;
                }
            }
        }
        fclose(f);
    }
    return 0;
}

/* --- X11 (XKB groups) */
typedef struct {
    unsigned char group, locked_group;
    unsigned short base_group, latched_group;
    unsigned char mods, base_mods, latched_mods, locked_mods, compat_state, grab_mods, compat_grab_mods, lookup_mods,
        compat_lookup_mods;
    unsigned short ptr_buttons;
} XkbStateRec;
typedef struct { char *res_name, *res_class; } XClassHint;
static struct {
    void *dpy;
    void *(*XOpenDisplay)(const char *);
    int (*XkbGetState)(void *, unsigned, XkbStateRec *);
    int (*XkbLockGroup)(void *, unsigned, unsigned);
    unsigned long (*XInternAtom)(void *, const char *, int);
    int (*XGetWindowProperty)(void *, unsigned long, unsigned long, long, long, int, unsigned long, unsigned long *,
                              int *, unsigned long *, unsigned long *, unsigned char **);
    int (*XFree)(void *);
    int (*XFlush)(void *);
    unsigned long (*XDefaultRootWindow)(void *);
    int (*XGetClassHint)(void *, unsigned long, XClassHint *);
    int (*XSync)(void *, int);
} X;

static int x11_open(void)
{
    if (X.dpy)
        return 1;
    if (!getenv("DISPLAY"))
        return 0;
    void *h = dlopen("libX11.so.6", RTLD_NOW);
    if (!h)
        return 0;
#define XL(f) X.f = (__typeof__(X.f))dlsym(h, #f); if (!X.f) return 0;
    XL(XOpenDisplay) XL(XkbGetState) XL(XkbLockGroup) XL(XInternAtom) XL(XGetWindowProperty) XL(XFree) XL(XFlush)
    XL(XDefaultRootWindow) XL(XGetClassHint) XL(XSync)
#undef XL
    X.dpy = X.XOpenDisplay(NULL);
    return X.dpy != NULL;
}

static unsigned char *x11_prop(unsigned long win, const char *name, unsigned long *n)
{
    unsigned long type, after;
    int fmt;
    unsigned char *data = NULL;
    if (X.XGetWindowProperty(X.dpy, win, X.XInternAtom(X.dpy, name, 0), 0, 4096, 0, 0 /* AnyPropertyType */, &type,
                             &fmt, n, &after, &data) != 0 || !data)
        return NULL;
    return data;
}

static void x11_layouts(void)
{
    unsigned long n = 0;
    unsigned char *d = x11_prop(X.XDefaultRootWindow(X.dpy), "_XKB_RULES_NAMES", &n);
    if (!d)
        return;
    const char *f[5] = {"", "", "", "", ""};  /* rules, model, layout, variant, options */
    unsigned long i = 0;
    for (int k = 0; k < 5 && i < n; k++) {
        f[k] = (const char *)d + i;
        i += strlen(f[k]) + 1;
    }
    lay_from_lists(f[2], f[3]);
    X.XFree(d);
}

static int x11_current(void)
{
    XkbStateRec st;
    memset(&st, 0, sizeof st);
    if (X.XkbGetState(X.dpy, 0x0100 /* XkbUseCoreKbd */, &st) != 0)
        return -1;
    return st.group;
}

static void x11_active_class(char *out, size_t cap)
{
    out[0] = 0;
    unsigned long n = 0;
    unsigned char *d = x11_prop(X.XDefaultRootWindow(X.dpy), "_NET_ACTIVE_WINDOW", &n);
    if (!d)
        return;
    unsigned long w = n ? *(unsigned long *)d : 0;
    X.XFree(d);
    XClassHint ch = {NULL, NULL};
    if (w && X.XGetClassHint(X.dpy, w, &ch)) {
        snprintf(out, cap, "%s", ch.res_class ? ch.res_class : ch.res_name ? ch.res_name : "");
        if (ch.res_name) X.XFree(ch.res_name);
        if (ch.res_class) X.XFree(ch.res_class);
    }
}

/* --- keys from remote desktop programs on X11 (RustDesk, VNC, on-screen keyboards)
 * They type through XTest, not through a device in /dev/input, so the service does not see them. The helper watches
 * the X input devices that have no device node (the XTest keyboard and pointer) and passes their key presses and
 * clicks to the service as "K code value" (evdev codes); real keyboards are not passed: the service reads those
 * itself. Nothing is stored or sent anywhere else. */
typedef struct { int deviceid, mask_len; unsigned char *mask; } XIEventMask;
typedef struct { int deviceid; char *name; int use, attachment, enabled, num_classes; void **classes; } XIDeviceInfo;
typedef struct {
    int type;
    unsigned long serial;
    int send_event;
    void *display;
    int extension, evtype;
    unsigned int cookie;
    void *data;
} XGenericEventCookie;
typedef struct {
    int type;
    unsigned long serial;
    int send_event;
    void *display;
    int extension, evtype;
    unsigned long time;
    int deviceid, sourceid, detail, flags;
} XIRawEventHead;
enum { XI_HIERARCHY = 11, XI_RAW_KEY_PRESS = 13, XI_RAW_KEY_RELEASE = 14, XI_RAW_BUTTON_PRESS = 15, GENERIC_EVENT = 35,
       XI_SLAVE_POINTER = 3, XI_SLAVE_KEYBOARD = 4, XI_FLOATING = 5, MAX_REMOTE = 16 };
static struct {
    void *dpy;
    int opcode, n, ids[MAX_REMOTE];
    int (*XQueryExtension)(void *, const char *, int *, int *, int *);
    int (*XPending)(void *);
    int (*XNextEvent)(void *, void *);
    int (*XGetEventData)(void *, XGenericEventCookie *);
    void (*XFreeEventData)(void *, XGenericEventCookie *);
    int (*XConnectionNumber)(void *);
    int (*XCloseDisplay)(void *);
    int (*XIQueryVersion)(void *, int *, int *);
    int (*XISelectEvents)(void *, unsigned long, XIEventMask *, int);
    XIDeviceInfo *(*XIQueryDevice)(void *, int, int *);
    void (*XIFreeDeviceInfo)(XIDeviceInfo *);
    int (*XTestFakeKeyEvent)(void *, unsigned, int, unsigned long);  /* optional: libXtst */
    int (*XIGetProperty)(void *, int, unsigned long, long, long, int, unsigned long, unsigned long *, int *,
                         unsigned long *, unsigned long *, unsigned char **);
} R;
static int g_remotePrint;  /* "fastrevers --probe-remote": prints the passed keys instead of sending them */

/* The slave devices with no "Device Node": XTest and other virtual input that the service cannot read. */
static void remote_devices(void)
{
    R.n = 0;
    int nd = 0;
    XIDeviceInfo *d = R.XIQueryDevice(R.dpy, 0 /* XIAllDevices */, &nd);
    if (!d)
        return;
    unsigned long node = X.XInternAtom(R.dpy, "Device Node", 0);
    for (int i = 0; i < nd && R.n < MAX_REMOTE; i++) {
        if (d[i].use != XI_SLAVE_KEYBOARD && d[i].use != XI_SLAVE_POINTER && d[i].use != XI_FLOATING)
            continue;
        if (d[i].name && !strcmp(d[i].name, FR_VIRTUAL_NAME))
            continue;
        unsigned long type = 0, items = 0, after = 0;
        int fmt = 0;
        unsigned char *data = NULL;
        int has_node = R.XIGetProperty(R.dpy, d[i].deviceid, node, 0, 64, 0, 0 /* AnyPropertyType */, &type, &fmt,
                                       &items, &after, &data) == 0 && type != 0;
        if (data)
            X.XFree(data);
        if (!has_node)
            R.ids[R.n++] = d[i].deviceid;
    }
    R.XIFreeDeviceInfo(d);
}

/* Opens a second X connection for the raw input events; returns its fd, or -1 (no X11, no XInput 2). */
static int remote_open(void)
{
    if (R.dpy)
        return R.XConnectionNumber(R.dpy);
    if (!X.dpy)
        return -1;
    void *h = dlopen("libX11.so.6", RTLD_NOW), *hi = dlopen("libXi.so.6", RTLD_NOW);
    if (!h || !hi)
        return -1;
#define RL(lib, f) R.f = (__typeof__(R.f))dlsym(lib, #f); if (!R.f) return -1;
    RL(h, XQueryExtension) RL(h, XPending) RL(h, XNextEvent) RL(h, XGetEventData) RL(h, XFreeEventData)
    RL(h, XConnectionNumber) RL(h, XCloseDisplay) RL(hi, XIQueryVersion) RL(hi, XISelectEvents) RL(hi, XIQueryDevice)
    RL(hi, XIFreeDeviceInfo) RL(hi, XIGetProperty)
#undef RL
    void *dpy = X.XOpenDisplay(NULL);
    if (!dpy)
        return -1;
    int ev, err, major = 2, minor = 2;
    if (!R.XQueryExtension(dpy, "XInputExtension", &R.opcode, &ev, &err) || R.XIQueryVersion(dpy, &major, &minor) != 0) {
        R.XCloseDisplay(dpy);
        return -1;
    }
    unsigned char m[4] = {0};
    m[XI_HIERARCHY >> 3] |= 1 << (XI_HIERARCHY & 7);
    m[XI_RAW_KEY_PRESS >> 3] |= 1 << (XI_RAW_KEY_PRESS & 7);
    m[XI_RAW_KEY_RELEASE >> 3] |= 1 << (XI_RAW_KEY_RELEASE & 7);
    m[XI_RAW_BUTTON_PRESS >> 3] |= 1 << (XI_RAW_BUTTON_PRESS & 7);
    XIEventMask em = {0 /* XIAllDevices */, sizeof m, m};
    R.XISelectEvents(dpy, X.XDefaultRootWindow(dpy), &em, 1);
    X.XFlush(dpy);
    R.dpy = dpy;
    void *ht = dlopen("libXtst.so.6", RTLD_NOW);
    if (ht)
        R.XTestFakeKeyEvent = (__typeof__(R.XTestFakeKeyEvent))dlsym(ht, "XTestFakeKeyEvent");
    remote_devices();
    return R.XConnectionNumber(dpy);
}

static int remote_device(int id)
{
    for (int i = 0; i < R.n; i++)
        if (R.ids[i] == id)
            return 1;
    return 0;
}

static void remote_read(void)
{
    long ev[24];  /* XEvent */
    while (R.XPending(R.dpy) > 0) {
        R.XNextEvent(R.dpy, ev);
        XGenericEventCookie *c = (XGenericEventCookie *)ev;
        if (c->type != GENERIC_EVENT || c->extension != R.opcode || !R.XGetEventData(R.dpy, c))
            continue;
        if (c->evtype == XI_HIERARCHY) {
            remote_devices();
        } else {
            const XIRawEventHead *r = (const XIRawEventHead *)c->data;
            /* each event also comes once more for the master device: only the slave's copy is taken */
            if (r->deviceid == r->sourceid && remote_device(r->sourceid)) {
                int code = -1, value = 1;
                if (c->evtype == XI_RAW_BUTTON_PRESS && r->detail >= 1 && r->detail <= 3)
                    code = r->detail == 1 ? BTN_LEFT : r->detail == 2 ? BTN_MIDDLE : BTN_RIGHT;
                else if (c->evtype != XI_RAW_BUTTON_PRESS && r->detail >= 8 && r->detail < 256 + 8)
                    code = r->detail - 8, value = c->evtype == XI_RAW_KEY_PRESS;
                if (code >= 0 && g_remotePrint)
                    printf("K %d %d (device %d)\n", code, value, r->sourceid), fflush(stdout);
                else if (code >= 0 && g_sock >= 0)
                    svc_send("K %d %d", code, value);
            }
        }
        R.XFreeEventData(R.dpy, c);
    }
}

/* --- KDE Plasma */
static int kde_layouts(void)
{
    if (!g_bus)
        return 0;
    sd_bus_message *m = NULL;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    if (B.sd_bus_call_method(g_bus, "org.kde.keyboard", "/Layouts", "org.kde.KeyboardLayouts", "getLayoutsList", &e, &m,
                             "") < 0) {
        B.sd_bus_error_free(&e);
        return 0;
    }
    if (B.sd_bus_message_enter_container(m, 'a', "(sss)") > 0) {
        const char *s, *v, *d;
        while (B.sd_bus_message_read(m, "(sss)", &s, &v, &d) > 0)
            lay_add(s, v, d);
        B.sd_bus_message_exit_container(m);
    }
    B.sd_bus_message_unref(m);
    return g_nlay > 0;
}

static int kde_current(void)
{
    sd_bus_message *m = NULL;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    uint32_t idx = 0;
    if (B.sd_bus_call_method(g_bus, "org.kde.keyboard", "/Layouts", "org.kde.KeyboardLayouts", "getLayout", &e, &m, "") <
            0 ||
        B.sd_bus_message_read(m, "u", &idx) < 0) {
        B.sd_bus_error_free(&e);
        if (m) B.sd_bus_message_unref(m);
        return -1;
    }
    B.sd_bus_message_unref(m);
    return (int)idx;
}

static int kde_switch(int idx)
{
    sd_bus_message *m = NULL;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    int r = B.sd_bus_call_method(g_bus, "org.kde.keyboard", "/Layouts", "org.kde.KeyboardLayouts", "setLayout", &e, &m,
                                 "u", (uint32_t)idx);
    B.sd_bus_error_free(&e);
    if (m) B.sd_bus_message_unref(m);
    return r >= 0;
}

/* --- Cinnamon on X11 (6.6 and later, which manages the layouts itself)
 * Cinnamon remembers its current layout and applies it again each time the keyboard in use changes (our virtual
 * keyboard after the real one or a remote desktop's one): a layout switched past it is lost after some 50 ms, in the
 * middle of a word. So it is asked to switch. Older versions have no such methods and work as plain X11. */
static int cinnamon_sources(int add, int *active)
{
    if (!g_bus)
        return 0;
    sd_bus_message *m = NULL;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    int n = 0;
    if (B.sd_bus_call_method(g_bus, "org.Cinnamon", "/org/Cinnamon", "org.Cinnamon", "GetInputSources", &e, &m, "") < 0) {
        B.sd_bus_error_free(&e);
        return 0;
    }
    if (B.sd_bus_message_enter_container(m, 'a', "(ssisssssssib)") > 0) {
        const char *type, *id, *name, *brief, *flag, *xkb, *layout, *variant, *prefs;
        int index, dupe, on;
        while (B.sd_bus_message_read(m, "(ssisssssssib)", &type, &id, &index, &name, &brief, &flag, &xkb, &layout,
                                     &variant, &prefs, &dupe, &on) > 0) {
            if (add)
                lay_add(layout, variant, name);
            if (on && active)
                *active = index;
            n++;
        }
        B.sd_bus_message_exit_container(m);
    }
    B.sd_bus_message_unref(m);
    return n;
}

/* Cinnamon puts at most three layouts into one X keymap; with more, the X group is not the index. */
static int cinnamon_current(void)
{
    int group = x11_current(), active = -1;
    if (g_nlay <= 3 && group >= 0 && group < g_nlay)
        return group;
    cinnamon_sources(0, &active);
    return active;
}

static void cinnamon_switch(int idx)
{
    sd_bus_message *m = NULL;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    B.sd_bus_call_method(g_bus, "org.Cinnamon", "/org/Cinnamon", "org.Cinnamon", "ActivateInputSourceIndex", &e, &m, "i", idx);
    B.sd_bus_error_free(&e);
    if (m) B.sd_bus_message_unref(m);
    if (g_nlay <= 3 && x11_current() != idx) {  /* Cinnamon thought it was already on */
        X.XkbLockGroup(X.dpy, 0x0100, (unsigned)idx);
        X.XSync(X.dpy, 0);
    }
}

/* --- GNOME and relatives: input sources in their settings, switched with the desktop's shortcut */
static char g_gnSources[FR_MAX_LAYOUTS][64];

static int gsettings_get(const char *schema, const char *key, char *out, size_t cap)
{
    char *argv[] = {"gsettings", "get", (char *)schema, (char *)key, NULL};
    return run(argv, out, cap, 2000) == 0;
}

/* "[('xkb', 'us'), ('xkb', 'ru+phonetic')]" -> ids "us", "ru+phonetic" (non-xkb sources keep their type) */
static int gnome_parse(const char *s, char ids[][64], int cap)
{
    int n = 0;
    for (const char *p = s; (p = strstr(p, "('")) && n < cap;) {
        p += 2;
        const char *q = strstr(p, "', '");
        if (!q)
            break;
        const char *r = strstr(q + 4, "')");
        if (!r)
            break;
        if (q - p == 3 && !strncmp(p, "xkb", 3))
            snprintf(ids[n], 64, "%.*s", (int)(r - q - 4), q + 4);
        else
            snprintf(ids[n], 64, "#%.*s", (int)(r - q - 4), q + 4);
        n++;
        p = r;
    }
    return n;
}

static int gnome_layouts(void)
{
    char out[2048];
    if (!gsettings_get("org.gnome.desktop.input-sources", "sources", out, sizeof out))
        return 0;
    int n = gnome_parse(out, g_gnSources, FR_MAX_LAYOUTS);
    for (int i = 0; i < n; i++) {
        char layout[64], *plus;
        snprintf(layout, sizeof layout, "%s", g_gnSources[i][0] == '#' ? "xx" : g_gnSources[i]);
        plus = strchr(layout, '+');
        if (plus) *plus = 0;
        lay_add(layout, plus ? plus + 1 : "", NULL);
    }
    return g_nlay > 0;
}

/* The most recently used first: the active source is the first of mru-sources that is still in sources. */
static int gnome_mru(int order[FR_MAX_LAYOUTS])
{
    char out[2048], ids[FR_MAX_LAYOUTS * 2][64];
    int n = 0, used[FR_MAX_LAYOUTS] = {0};
    if (gsettings_get("org.gnome.desktop.input-sources", "mru-sources", out, sizeof out)) {
        int m = gnome_parse(out, ids, FR_MAX_LAYOUTS * 2);
        for (int i = 0; i < m; i++)
            for (int j = 0; j < g_nlay; j++)
                if (!used[j] && !strcmp(ids[i], g_gnSources[j])) {
                    used[j] = 1;
                    order[n++] = j;
                }
    }
    for (int j = 0; j < g_nlay; j++)
        if (!used[j])
            order[n++] = j;
    return n;
}

static int key_code(const char *name)
{
    static const char *const row1 = "qwertyuiop", *const row2 = "asdfghjkl", *const row3 = "zxcvbnm";
    if (strlen(name) == 1) {
        char c = (char)tolower((unsigned char)name[0]);
        const char *p;
        if ((p = strchr(row1, c))) return KEY_Q + (int)(p - row1);
        if ((p = strchr(row2, c))) return KEY_A + (int)(p - row2);
        if ((p = strchr(row3, c))) return KEY_Z + (int)(p - row3);
        if (c >= '1' && c <= '9') return KEY_1 + c - '1';
        if (c == '0') return KEY_0;
    }
    if (!strcasecmp(name, "space")) return KEY_SPACE;
    if (!strcasecmp(name, "Tab")) return KEY_TAB;
    if (!strcasecmp(name, "Caps_Lock")) return KEY_CAPSLOCK;
    if (!strcasecmp(name, "Shift_L") || !strcasecmp(name, "Shift")) return KEY_LEFTSHIFT;
    if (!strcasecmp(name, "Alt_L") || !strcasecmp(name, "Alt")) return KEY_LEFTALT;
    return 0;
}

/* "<Super>space" -> "125 57" (mods joined by '+') */
static int accel_parse(const char *a, char *mods, size_t mc, int *key)
{
    mods[0] = 0;
    *key = 0;
    while (*a == '<') {
        const char *e = strchr(a, '>');
        if (!e)
            return 0;
        int code = 0;
        size_t n = (size_t)(e - a - 1);
        if (!strncasecmp(a + 1, "Super", n)) code = KEY_LEFTMETA;
        else if (!strncasecmp(a + 1, "Shift", n)) code = KEY_LEFTSHIFT;
        else if (!strncasecmp(a + 1, "Alt", n)) code = KEY_LEFTALT;
        else if (!strncasecmp(a + 1, "Control", n) || !strncasecmp(a + 1, "Primary", n) || !strncasecmp(a + 1, "Ctrl", n))
            code = KEY_LEFTCTRL;
        if (code) {
            size_t l = strlen(mods);
            snprintf(mods + l, mc - l, "%s%d", l ? "+" : "", code);
        }
        a = e + 1;
    }
    *key = key_code(a);
    if (!mods[0])
        snprintf(mods, mc, "-");
    return *key > 0;
}

static int gnome_shortcut(char *mods, size_t mc, int *key)
{
    char out[512];
    if (!gsettings_get("org.gnome.desktop.wm.keybindings", "switch-input-source", out, sizeof out))
        return 0;
    for (const char *p = out; (p = strchr(p, '\'')); ) {
        const char *e = strchr(p + 1, '\'');
        if (!e)
            break;
        char a[128];
        snprintf(a, sizeof a, "%.*s", (int)(e - p - 1), p + 1);
        if (accel_parse(a, mods, mc, key))
            return 1;
        p = e + 1;
    }
    return 0;
}

/* --- Sway and Hyprland */
static char g_json[1 << 16];

static int json_int_after(const char *s, const char *key)
{
    const char *p = strstr(s, key);
    if (!p)
        return -1;
    p = strchr(p + strlen(key), ':');
    return p ? atoi(p + 1) : -1;
}

static void json_str_after(const char *s, const char *key, char *out, size_t cap)
{
    out[0] = 0;
    const char *p = strstr(s, key);
    if (!p || !(p = strchr(p + strlen(key), ':')) || !(p = strchr(p, '"')))
        return;
    const char *e = strchr(p + 1, '"');
    if (e)
        snprintf(out, cap, "%.*s", (int)(e - p - 1), p + 1);
}

static const char *sway_keyboard(void)
{
    char *argv[] = {"swaymsg", "-t", "get_inputs", "-r", NULL};
    if (run(argv, g_json, sizeof g_json, 2000) != 0)
        return NULL;
    return strstr(g_json, "\"type\": \"keyboard\"") ? strstr(g_json, "\"type\": \"keyboard\"")
                                                    : strstr(g_json, "\"type\":\"keyboard\"");
}

static int sway_layouts(void)
{
    const char *k = sway_keyboard();
    const char *p = k ? strstr(k, "\"xkb_layout_names\"") : NULL;
    if (!p || !(p = strchr(p, '[')))
        return 0;
    const char *end = strchr(p, ']');
    while (end && (p = strchr(p, '"')) && p < end) {
        const char *e = strchr(p + 1, '"');
        char desc[96], layout[32] = "", variant[48] = "";
        snprintf(desc, sizeof desc, "%.*s", (int)(e - p - 1), p + 1);
        if (!desc_lookup(desc, layout, sizeof layout, variant, sizeof variant))
            snprintf(layout, sizeof layout, "xx");
        lay_add(layout, variant, desc);
        p = e + 1;
    }
    return g_nlay > 0;
}

static int sway_current(void)
{
    const char *k = sway_keyboard();
    return k ? json_int_after(k, "\"xkb_active_layout_index\"") : -1;
}

static const char *hypr_main_keyboard(void)
{
    char *argv[] = {"hyprctl", "devices", "-j", NULL};
    if (run(argv, g_json, sizeof g_json, 2000) != 0)
        return NULL;
    const char *kb = strstr(g_json, "\"keyboards\"");
    if (!kb)
        return NULL;
    const char *m = strstr(kb, "\"main\": true");
    if (!m)
        return strchr(kb, '{');
    const char *s = m;  /* back to the object start */
    while (s > kb && *s != '{')
        s--;
    return s;
}

static int hypr_layouts(void)
{
    const char *k = hypr_main_keyboard();
    if (!k)
        return 0;
    char layout[256], variant[256];
    json_str_after(k, "\"layout\"", layout, sizeof layout);
    json_str_after(k, "\"variant\"", variant, sizeof variant);
    lay_from_lists(layout, variant);
    return g_nlay > 0;
}

static int hypr_current(void)
{
    const char *k = hypr_main_keyboard();
    if (!k)
        return -1;
    char active[96];
    json_str_after(k, "\"active_keymap\"", active, sizeof active);
    char l[32], v[48];
    if (!desc_lookup(active, l, sizeof l, v, sizeof v))
        return -1;
    for (int i = 0; i < g_nlay; i++)
        if (!strcmp(g_lay[i].layout, l) && !strcmp(g_lay[i].variant, v))
            return i;
    for (int i = 0; i < g_nlay; i++)
        if (!strcmp(g_lay[i].layout, l))
            return i;
    return -1;
}

/* --- the manual-only mode: layouts from the system settings, the switch shortcut from settings.ini */
static char g_manualMods[64] = "125", g_manualKeyName[32] = "space";

static void manual_layouts(void)
{
    char out[4096], layouts[256] = "", variants[256] = "";
    FILE *f = fopen("/etc/default/keyboard", "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            sscanf(line, "XKBLAYOUT=\"%255[^\"]\"", layouts);
            sscanf(line, "XKBVARIANT=\"%255[^\"]\"", variants);
        }
        fclose(f);
    }
    if (!layouts[0]) {
        char *argv[] = {"localectl", "status", NULL};
        if (run(argv, out, sizeof out, 2000) == 0) {
            const char *p = strstr(out, "X11 Layout:");
            if (p) sscanf(p + 11, " %255s", layouts);
            p = strstr(out, "X11 Variant:");
            if (p) sscanf(p + 12, " %255s", variants);
        }
    }
    if (layouts[0])
        lay_from_lists(layouts, variants);
}

static int is_wayland(void) { return getenv("WAYLAND_DISPLAY") != NULL || (getenv("XDG_SESSION_TYPE") && !strcmp(getenv("XDG_SESSION_TYPE"), "wayland")); }

static int desktop_has(const char *name)
{
    const char *d = getenv("XDG_CURRENT_DESKTOP");
    return d && strcasestr(d, name);
}

static void layouts_detect(void)
{
    g_nlay = 0;
    g_bk = BK_NONE;
    if (getenv("SWAYSOCK") && have("swaymsg") && sway_layouts()) g_bk = BK_SWAY;
    else if (getenv("HYPRLAND_INSTANCE_SIGNATURE") && have("hyprctl") && hypr_layouts()) g_bk = BK_HYPR;
    else if (desktop_has("KDE") && kde_layouts()) g_bk = BK_KDE;
    else if ((desktop_has("GNOME") || desktop_has("Unity") || desktop_has("Budgie") || desktop_has("Pantheon")) &&
             have("gsettings") && gnome_layouts())
        g_bk = BK_GNOME;
    else if (desktop_has("Cinnamon") && !is_wayland() && x11_open() && cinnamon_sources(1, NULL) > 0) g_bk = BK_CINNAMON;
    else if (!is_wayland() && x11_open() && (g_nlay = 0, x11_layouts(), g_nlay > 0)) g_bk = BK_X11;
    else {
        manual_layouts();
        g_bk = BK_MANUAL;
    }
    char spec[1024] = "";
    for (int i = 0; i < g_nlay; i++) {
        size_t l = strlen(spec);
        snprintf(spec + l, sizeof spec - l, "%s%s:%s:%s", i ? " " : "", g_lay[i].lang, g_lay[i].layout,
                 g_lay[i].variant[0] ? g_lay[i].variant : "-");
    }
    svc_send("Y %s", spec);
    /* in the manual-only mode the active layout is not known: only the double Shift / Pause fix works */
    svc_send_options();
}

static int current_index(void)
{
    switch (g_bk) {
    case BK_KDE: return kde_current();
    case BK_GNOME: {
        int order[FR_MAX_LAYOUTS];
        return gnome_mru(order) ? order[0] : -1;
    }
    case BK_X11: return x11_current();
    case BK_CINNAMON: return cinnamon_current();
    case BK_SWAY: return sway_current();
    case BK_HYPR: return hypr_current();
    case BK_MANUAL: return g_manualCur;
    }
    return -1;
}

static int app_excluded(void)
{
    char app[256] = "";
    if (g_bk == BK_SWAY) {
        char *argv[] = {"swaymsg", "-t", "get_tree", "-r", NULL};
        if (run(argv, g_json, sizeof g_json, 2000) == 0) {
            const char *f = strstr(g_json, "\"focused\": true");
            if (f) {  /* the focused node's app_id or window class comes after it in the same object */
                const char *a = strstr(f, "\"app_id\"");
                if (a) json_str_after(a, "\"app_id\"", app, sizeof app);
                if (!app[0] && (a = strstr(f, "\"class\""))) json_str_after(a, "\"class\"", app, sizeof app);
            }
        }
    } else if (g_bk == BK_HYPR) {
        char *argv[] = {"hyprctl", "activewindow", "-j", NULL};
        if (run(argv, g_json, sizeof g_json, 2000) == 0)
            json_str_after(g_json, "\"class\"", app, sizeof app);
    } else if (!is_wayland() && x11_open()) {
        x11_active_class(app, sizeof app);
    }
    if (!app[0])
        return 0;
    ls_char w[256];
    int n = ls_from_utf8(app, strlen(app), w, 255);
    return ls_app_excluded(w, n);
}

static void do_switch(int idx)
{
    if (idx < 0 || idx >= g_nlay) {
        svc_send("OK");
        return;
    }
    switch (g_bk) {
    case BK_KDE: kde_switch(idx); break;
    case BK_CINNAMON: cinnamon_switch(idx); break;
    case BK_X11: X.XkbLockGroup(X.dpy, 0x0100, (unsigned)idx); X.XSync(X.dpy, 0); break;
    case BK_SWAY: {
        char n[16];
        snprintf(n, sizeof n, "%d", idx);
        char *argv[] = {"swaymsg", "input", "type:keyboard", "xkb_switch_layout", n, NULL};
        char out[512];
        run(argv, out, sizeof out, 2000);
        break;
    }
    case BK_HYPR: {
        char n[16];
        snprintf(n, sizeof n, "%d", idx);
        char *argv[] = {"hyprctl", "switchxkblayout", "all", n, NULL};
        char out[512];
        run(argv, out, sizeof out, 2000);
        break;
    }
    case BK_GNOME: {
        int order[FR_MAX_LAYOUTS], n = gnome_mru(order), pos = 1;
        for (int i = 0; i < n; i++)
            if (order[i] == idx) pos = i;
        char mods[64];
        int key;
        if (pos > 0 && gnome_shortcut(mods, sizeof mods, &key)) {
            svc_send("P %s %d %d", mods, key, !strcmp(mods, "-") ? 1 : pos);
            return;
        }
        break;
    }
    case BK_MANUAL: {
        int key = key_code(g_manualKeyName);
        g_manualCur = idx;
        if (key) {
            svc_send("P %s %d 1", g_manualMods, key);
            return;
        }
        break;
    }
    }
    svc_send("OK");
}

/* ------------------------------------------------------------------ notifications */
static uint32_t g_noteUpdate, g_noteConsent;

static uint32_t notify(const char *summary, const char *body, const char *const *actions)
{
    if (!g_bus)
        return 0;
    sd_bus_message *m = NULL, *reply = NULL;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    uint32_t id = 0;
    if (B.sd_bus_message_new_method_call(g_bus, &m, "org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                         "org.freedesktop.Notifications", "Notify") < 0)
        return 0;
    B.sd_bus_message_append(m, "susss", "FastRevers", (uint32_t)0, "fastrevers", summary, body);
    B.sd_bus_message_open_container(m, 'a', "s");
    for (int i = 0; actions && actions[i]; i++)
        B.sd_bus_message_append_basic(m, 's', actions[i]);
    B.sd_bus_message_close_container(m);
    B.sd_bus_message_append(m, "a{sv}i", 0, (int32_t)-1);
    if (B.sd_bus_call(g_bus, m, 0, &e, &reply) >= 0)
        B.sd_bus_message_read(reply, "u", &id);
    B.sd_bus_error_free(&e);
    if (reply) B.sd_bus_message_unref(reply);
    B.sd_bus_message_unref(m);
    return id;
}

/* ------------------------------------------------------------------ update check */
static char g_updLatest[32];
static void tray_changed(void);

static int version_newer(const char *a, const char *b)
{
    int x[3] = {0}, y[3] = {0};
    sscanf(a, "%d.%d.%d", &x[0], &x[1], &x[2]);
    sscanf(b, "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; i++)
        if (x[i] != y[i])
            return x[i] > y[i];
    return 0;
}

/* The check runs in the background (curl or wget into a file); check_update_done handles the answer. */
static pid_t g_checkPid;
static int g_checkManual;
static char g_checkFile[620];

static void check_update(int manual)
{
    if (g_checkPid > 0)
        return;
    g_updLast = (long)time(NULL);
    settings_save();
    g_checkManual = manual;
    snprintf(g_checkFile, sizeof g_checkFile, "%s/version.json.tmp", g_dir);
    if (have("curl")) {
        char *argv[] = {"curl", "-fsSL", "--max-time", "30", "--max-filesize", "65536", "--proto", "=https",
                        "--proto-redir", "=https", "-A", "FastRevers", (char *)kVersionUrl, NULL};
        g_checkPid = spawn_bg(argv, g_checkFile);
    } else if (have("wget")) {
        char *argv[] = {"wget", "-q", "-O", "-", "--timeout=30", "--https-only", "--no-cookies", "-U", "FastRevers",
                        (char *)kVersionUrl, NULL};
        g_checkPid = spawn_bg(argv, g_checkFile);
    }
    if (g_checkPid <= 0 && manual)
        notify(T("Не удалось проверить обновления", "Could not check for updates"),
               T("Нужна программа curl или wget.", "curl or wget is needed."), NULL);
}

static void check_update_done(int code)
{
    char out[65536] = "";
    int manual = g_checkManual;
    FILE *f = fopen(g_checkFile, "r");
    if (f) {
        size_t n = fread(out, 1, sizeof out - 1, f);
        out[n] = 0;
        fclose(f);
    }
    unlink(g_checkFile);
    char v[32] = "";
    if (code == 0)
        json_str_after(out, "\"version\"", v, sizeof v);
    for (char *p = v; *p; p++)
        if (!isdigit((unsigned char)*p) && *p != '.')
            v[0] = 0;
    if (v[0] && version_newer(v, LS_VERSION)) {
        snprintf(g_updLatest, sizeof g_updLatest, "%s", v);
        tray_changed();
        if (!manual && g_updAuto && g_sock >= 0) {
            svc_send("U");  /* "Install updates automatically": the service installs it and restarts */
        } else if (manual || strcmp(g_updShown, v)) {
            snprintf(g_updShown, sizeof g_updShown, "%s", v);
            settings_save();
            char title[128];
            snprintf(title, sizeof title, T("Вышла FastRevers %s", "FastRevers %s is out"), v);
            static const char *acts_ru[] = {"update", "Обновить", NULL}, *acts_en[] = {"update", "Update", NULL};
            g_noteUpdate = notify(title, T("Нажмите «Обновить» или выберите «Обновить» в меню FastRevers.",
                                           "Press Update or choose Update in the FastRevers menu."),
                                  g_ru ? acts_ru : acts_en);
        }
    } else if (manual) {
        if (v[0]) {
            char body[128];
            snprintf(body, sizeof body, T("У вас последняя версия FastRevers %s.", "You have the latest version, FastRevers %s."),
                     LS_VERSION);
            notify(T("Обновлений нет", "No updates"), body, NULL);
        } else {
            notify(T("Не удалось проверить обновления", "Could not check for updates"),
                   T("Нет связи с fastrevers.com. Попробуйте позже.", "fastrevers.com could not be reached. Try again later."),
                   NULL);
        }
    }
}

static void install_update(void)
{
    if (!g_updLatest[0])
        return;
    if (g_sock < 0) {
        open_url(kReleases);
        return;
    }
    svc_send("U");  /* the service downloads it from github.com, checks the SHA-256 and installs it */
    notify(T("FastRevers обновляется", "FastRevers is updating"),
           T("Через минуту FastRevers перезапустится в новой версии.", "In a minute FastRevers restarts in the new version."),
           NULL);
}

static const char kConsentTitle_ru[] = "Проверять новые версии FastRevers?";
static const char kConsentTitle_en[] = "Check for new versions of FastRevers?";
static const char kConsentText_ru[] =
    "Раз в 12 часов программа будет узнавать на fastrevers.com номер последней версии. Набранный текст, настройки и "
    "исключения никуда не отправляются. Изменить можно в меню.";
static const char kConsentText_en[] =
    "Every 12 hours FastRevers will look up the latest version number on fastrevers.com. Nothing you type, no settings "
    "and no exceptions are sent. You can change this in the menu.";

/* The question at first start (variant A): a dialog if the desktop has one (it runs in the background, FastRevers
 * keeps working meanwhile), else a notification with buttons. */
static pid_t g_consentPid;

static void consent_by_notification(void)
{
    static const char *acts_ru[] = {"check", "Проверять", "later", "Не сейчас", NULL},
                      *acts_en[] = {"check", "Check", "later", "Not now", NULL};
    g_noteConsent = notify(T(kConsentTitle_ru, kConsentTitle_en), T(kConsentText_ru, kConsentText_en),
                           g_ru ? acts_ru : acts_en);
}

static void ask_consent(void)
{
    static char msg[1024];
    snprintf(msg, sizeof msg, "%s\n\n%s", T(kConsentTitle_ru, kConsentTitle_en), T(kConsentText_ru, kConsentText_en));
    char *yes = (char *)T("Проверять", "Check"), *no = (char *)T("Не сейчас", "Not now");
    if (have("kdialog") && (desktop_has("KDE") || !have("zenity"))) {
        char *argv[] = {"kdialog", "--title", "FastRevers", "--yes-label", yes, "--no-label", no, "--yesno", msg, NULL};
        g_consentPid = spawn_bg(argv, NULL);
    } else if (have("zenity")) {
        char *argv[] = {"zenity", "--question", "--title=FastRevers", "--width=420", "--text", msg, "--ok-label", yes,
                        "--cancel-label", no, NULL};
        g_consentPid = spawn_bg(argv, NULL);
    }
    if (g_consentPid <= 0)
        consent_by_notification();
}

static void consent_done(int code)
{
    if (code == 0 || code == 1) {
        g_updOn = code == 0;
        settings_save();
        tray_changed();
    } else {
        consent_by_notification();  /* the dialog could not be shown */
    }
}

static int on_action(sd_bus_message *m, void *ud, sd_bus_error *e)
{
    (void)ud;
    (void)e;
    uint32_t id;
    const char *key;
    if (B.sd_bus_message_read(m, "us", &id, &key) < 0)
        return 0;
    if (id && id == g_noteUpdate && !strcmp(key, "update"))
        install_update();
    if (id && id == g_noteConsent) {
        g_updOn = !strcmp(key, "check");
        settings_save();
        tray_changed();
    }
    return 0;
}

/* ------------------------------------------------------------------ tray icon and menu (StatusNotifierItem) */
enum { M_ROOT, M_ABOUT, M_SEPV, M_UPDATE, M_SEP0, M_AUTO, M_SHIFT, M_BACKUNDO, M_TWOCAPS, M_SETTINGS, M_EXC, M_EXCRELOAD, M_SEP1, M_UPDON,
       M_UPDAUTO, M_UPDNOW, M_SEP2, M_PRIVACY, M_DONATE, M_QUIT, M_COUNT };  /* M_ABOUT: installed version, always first */
static uint32_t g_menuRev = 1;
static int g_quit;

static const char *menu_label(int id, char *buf, size_t cap)
{
    switch (id) {
    case M_UPDATE: snprintf(buf, cap, T("Обновить до %s…", "Update to %s…"), g_updLatest); return buf;
    case M_AUTO: return T("Автопереключение", "Auto-switching");
    case M_SHIFT: return T("Двойной Shift — исправить", "Double Shift to fix");
    case M_BACKUNDO: return T("Отменять исправление клавишей Backspace", "Backspace right after a fix undoes it");
    case M_TWOCAPS: return T("Исправлять ДВе ЗАглавные в начале слова", "Fix TWo CApitals at the start of a word");
    case M_UPDAUTO: return T("Устанавливать обновления автоматически", "Install updates automatically");
    case M_SETTINGS: return T("Настройки…", "Settings…");
    case M_EXC: return T("Исключения…", "Exceptions…");
    case M_EXCRELOAD: return T("Перечитать исключения", "Reload exceptions");
    case M_UPDON: return T("Проверять обновления", "Check for updates");
    case M_UPDNOW: return T("Проверить сейчас", "Check now");
    case M_PRIVACY: return T("Конфиденциальность…", "Privacy…");
    case M_DONATE: return T("Поддержать проект…", "Support the project…");
    case M_ABOUT: snprintf(buf, cap, "FastRevers %s", LS_VERSION); return buf;
    case M_QUIT: return T("Выйти из FastRevers", "Quit FastRevers");
    }
    return "";
}

static int menu_visible(int id)
{
    if (id == M_UPDATE || id == M_SEP0)
        return g_updLatest[0] != 0;
    if (id == M_AUTO)
        return g_bk != BK_MANUAL;
    return 1;
}

static void menu_props(sd_bus_message *r, int id)
{
    char buf[128];
    B.sd_bus_message_open_container(r, 'a', "{sv}");
    if (id == M_ROOT) {
        B.sd_bus_message_append(r, "{sv}", "children-display", "s", "submenu");
    } else if (id == M_SEPV || id == M_SEP0 || id == M_SEP1 || id == M_SEP2) {
        B.sd_bus_message_append(r, "{sv}", "type", "s", "separator");
    } else {
        B.sd_bus_message_append(r, "{sv}", "label", "s", menu_label(id, buf, sizeof buf));
        if (id == M_ABOUT)
            B.sd_bus_message_append(r, "{sv}", "enabled", "b", 0);
        if (id == M_UPDAUTO && g_updOn != 1)
            B.sd_bus_message_append(r, "{sv}", "enabled", "b", 0);
        if (id == M_AUTO || id == M_SHIFT || id == M_UPDON || id == M_BACKUNDO || id == M_TWOCAPS || id == M_UPDAUTO) {
            int on = id == M_AUTO ? g_auto : id == M_SHIFT ? g_shift : id == M_BACKUNDO ? g_backUndo
                   : id == M_TWOCAPS ? g_twoCaps : id == M_UPDAUTO ? g_updAuto && g_updOn == 1 : g_updOn == 1;
            B.sd_bus_message_append(r, "{sv}", "toggle-type", "s", "checkmark");
            B.sd_bus_message_append(r, "{sv}", "toggle-state", "i", on);
        }
    }
    if (id != M_ROOT && !menu_visible(id))
        B.sd_bus_message_append(r, "{sv}", "visible", "b", 0);
    B.sd_bus_message_close_container(r);
}

static void menu_item(sd_bus_message *r, int id, int depth)
{
    B.sd_bus_message_open_container(r, 'r', "ia{sv}av");
    B.sd_bus_message_append(r, "i", id);
    menu_props(r, id);
    B.sd_bus_message_open_container(r, 'a', "v");
    if (id == M_ROOT && depth != 0)
        for (int c = 1; c < M_COUNT; c++) {
            B.sd_bus_message_open_container(r, 'v', "(ia{sv}av)");
            menu_item(r, c, depth - 1);
            B.sd_bus_message_close_container(r);
        }
    B.sd_bus_message_close_container(r);
    B.sd_bus_message_close_container(r);
}

static int m_get_layout(sd_bus_message *m, void *ud, sd_bus_error *e)
{
    (void)ud;
    (void)e;
    int32_t parent, depth;
    B.sd_bus_message_read(m, "ii", &parent, &depth);
    sd_bus_message *r = NULL;
    B.sd_bus_message_new_method_return(m, &r);
    B.sd_bus_message_append(r, "u", g_menuRev);
    menu_item(r, parent >= 0 && parent < M_COUNT ? parent : 0, depth);
    int ret = B.sd_bus_send(NULL, r, NULL);
    B.sd_bus_message_unref(r);
    return ret;
}

static int m_get_group(sd_bus_message *m, void *ud, sd_bus_error *e)
{
    (void)ud;
    (void)e;
    int32_t ids[64];
    int n = 0;
    if (B.sd_bus_message_enter_container(m, 'a', "i") > 0) {
        int32_t id;
        while (n < 64 && B.sd_bus_message_read(m, "i", &id) > 0)
            ids[n++] = id;
        B.sd_bus_message_exit_container(m);
    }
    sd_bus_message *r = NULL;
    B.sd_bus_message_new_method_return(m, &r);
    B.sd_bus_message_open_container(r, 'a', "(ia{sv})");
    for (int i = 0; i < n; i++) {
        if (ids[i] < 0 || ids[i] >= M_COUNT)
            continue;
        B.sd_bus_message_open_container(r, 'r', "ia{sv}");
        B.sd_bus_message_append(r, "i", ids[i]);
        menu_props(r, ids[i]);
        B.sd_bus_message_close_container(r);
    }
    B.sd_bus_message_close_container(r);
    int ret = B.sd_bus_send(NULL, r, NULL);
    B.sd_bus_message_unref(r);
    return ret;
}

static int m_get_property(sd_bus_message *m, void *ud, sd_bus_error *e)
{
    (void)ud;
    (void)e;
    int32_t id;
    const char *name;
    B.sd_bus_message_read(m, "is", &id, &name);
    char buf[128];
    if (!strcmp(name, "label") && id > 0 && id < M_COUNT)
        return B.sd_bus_reply_method_return(m, "v", "s", menu_label(id, buf, sizeof buf));
    return B.sd_bus_reply_method_return(m, "v", "s", "");
}

static void tray_changed(void)
{
    if (!g_bus || !B.sd_bus_emit_signal)
        return;
    g_menuRev++;
    B.sd_bus_emit_signal(g_bus, "/MenuBar", "com.canonical.dbusmenu", "LayoutUpdated", "ui", g_menuRev, (int32_t)0);
}

/* The settings window is another process (settings.h); it says with a signal what to do. */
static pid_t g_settingsPid;
static volatile sig_atomic_t g_reload, g_checkNow;
static void on_reload(int s) { (void)s; g_reload = 1; }
static void on_check_now(int s) { (void)s; g_checkNow = 1; }

static void settings_open(void)
{
    if (g_settingsPid > 0) {
        kill(g_settingsPid, SIGUSR1);  /* it is open: to the front */
        return;
    }
    char pid[16];
    snprintf(pid, sizeof pid, "%d", (int)getpid());
    char *argv[] = {"/proc/self/exe", "--settings", pid, g_bk == BK_MANUAL ? "0" : "1", NULL};
    g_settingsPid = spawn_bg(argv, NULL);
}

static void menu_click(int id)
{
    switch (id) {
    case M_SETTINGS: settings_open(); break;
    case M_UPDATE: install_update(); break;
    case M_AUTO: g_auto = !g_auto; settings_save(); svc_send_options(); break;
    case M_SHIFT: g_shift = !g_shift; settings_save(); svc_send_options(); break;
    case M_EXC: {
        exceptions_ensure();
        open_url(g_exc);
        break;
    }
    case M_EXCRELOAD: svc_send_exceptions(); break;
    case M_UPDON: g_updOn = g_updOn == 1 ? 0 : 1; settings_save(); break;
    case M_UPDAUTO: g_updAuto = !g_updAuto; settings_save(); break;
    case M_BACKUNDO: g_backUndo = !g_backUndo; settings_save(); svc_send_options(); break;
    case M_TWOCAPS: g_twoCaps = !g_twoCaps; settings_save(); svc_send_options(); break;
    case M_UPDNOW: check_update(1); break;
    case M_PRIVACY: open_url(LS_PRIVACY_URL); break;
    case M_DONATE: open_url(LS_DONATE_URL); break;
    case M_QUIT: g_quit = 1; break;
    }
    tray_changed();
}

static int m_event(sd_bus_message *m, void *ud, sd_bus_error *e)
{
    (void)ud;
    (void)e;
    int32_t id;
    const char *ev;
    B.sd_bus_message_read(m, "is", &id, &ev);
    if (!strcmp(ev, "clicked"))
        menu_click(id);
    return B.sd_bus_reply_method_return(m, "");
}

static int m_event_group(sd_bus_message *m, void *ud, sd_bus_error *e)
{
    (void)ud;
    (void)e;
    if (B.sd_bus_message_enter_container(m, 'a', "(isvu)") > 0) {
        while (B.sd_bus_message_enter_container(m, 'r', "isvu") > 0) {
            int32_t id;
            const char *ev;
            B.sd_bus_message_read(m, "is", &id, &ev);
            B.sd_bus_message_skip(m, "vu");
            B.sd_bus_message_exit_container(m);
            if (!strcmp(ev, "clicked"))
                menu_click(id);
        }
        B.sd_bus_message_exit_container(m);
    }
    return B.sd_bus_reply_method_return(m, "ai", 0);
}

static int m_about_to_show(sd_bus_message *m, void *ud, sd_bus_error *e)
{
    (void)ud;
    (void)e;
    return B.sd_bus_reply_method_return(m, "b", 0);
}

static int m_about_to_show_group(sd_bus_message *m, void *ud, sd_bus_error *e)
{
    (void)ud;
    (void)e;
    return B.sd_bus_reply_method_return(m, "aiai", 0, 0);
}

/* Properties of the tray item ("sni") and of its menu ("menu"); appended as a variant. */
static int prop_append(sd_bus_message *r, int menu, const char *name)
{
    if (menu) {
        if (!strcmp(name, "Version")) return B.sd_bus_message_append(r, "v", "u", (uint32_t)3);
        if (!strcmp(name, "TextDirection")) return B.sd_bus_message_append(r, "v", "s", "ltr");
        if (!strcmp(name, "Status")) return B.sd_bus_message_append(r, "v", "s", "normal");
        if (!strcmp(name, "IconThemePath")) return B.sd_bus_message_append(r, "v", "as", 0);
        return -1;
    }
    if (!strcmp(name, "Category")) return B.sd_bus_message_append(r, "v", "s", "ApplicationStatus");
    if (!strcmp(name, "Id")) return B.sd_bus_message_append(r, "v", "s", "fastrevers");
    if (!strcmp(name, "Title")) return B.sd_bus_message_append(r, "v", "s", "FastRevers");
    if (!strcmp(name, "Status")) return B.sd_bus_message_append(r, "v", "s", "Active");
    if (!strcmp(name, "WindowId")) return B.sd_bus_message_append(r, "v", "i", 0);
    if (!strcmp(name, "IconName")) return B.sd_bus_message_append(r, "v", "s", "fastrevers");
    if (!strcmp(name, "IconThemePath")) return B.sd_bus_message_append(r, "v", "s", FR_PREFIX "/icons");
    if (!strcmp(name, "OverlayIconName") || !strcmp(name, "AttentionIconName") || !strcmp(name, "AttentionMovieName"))
        return B.sd_bus_message_append(r, "v", "s", "");
    if (!strcmp(name, "IconPixmap") || !strcmp(name, "OverlayIconPixmap") || !strcmp(name, "AttentionIconPixmap"))
        return B.sd_bus_message_append(r, "v", "a(iiay)", 0);
    if (!strcmp(name, "ToolTip"))
        return B.sd_bus_message_append(r, "v", "(sa(iiay)ss)", "fastrevers", 0, "FastRevers " LS_VERSION, "");
    if (!strcmp(name, "ItemIsMenu")) return B.sd_bus_message_append(r, "v", "b", 1);
    if (!strcmp(name, "Menu")) return B.sd_bus_message_append(r, "v", "o", "/MenuBar");
    return -1;
}

static const char *const kSniProps[] = {"Category", "Id", "Title", "Status", "WindowId", "IconName", "IconThemePath",
                                        "OverlayIconName", "AttentionIconName", "IconPixmap", "ToolTip", "ItemIsMenu",
                                        "Menu", NULL};
static const char *const kMenuProps[] = {"Version", "TextDirection", "Status", "IconThemePath", NULL};

static const char kSniXml[] =
    "<node><interface name=\"org.kde.StatusNotifierItem\">"
    "<property name=\"Category\" type=\"s\" access=\"read\"/><property name=\"Id\" type=\"s\" access=\"read\"/>"
    "<property name=\"Title\" type=\"s\" access=\"read\"/><property name=\"Status\" type=\"s\" access=\"read\"/>"
    "<property name=\"WindowId\" type=\"i\" access=\"read\"/><property name=\"IconName\" type=\"s\" access=\"read\"/>"
    "<property name=\"IconThemePath\" type=\"s\" access=\"read\"/>"
    "<property name=\"OverlayIconName\" type=\"s\" access=\"read\"/>"
    "<property name=\"AttentionIconName\" type=\"s\" access=\"read\"/>"
    "<property name=\"IconPixmap\" type=\"a(iiay)\" access=\"read\"/>"
    "<property name=\"ToolTip\" type=\"(sa(iiay)ss)\" access=\"read\"/>"
    "<property name=\"ItemIsMenu\" type=\"b\" access=\"read\"/><property name=\"Menu\" type=\"o\" access=\"read\"/>"
    "<method name=\"ContextMenu\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/></method>"
    "<method name=\"Activate\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/></method>"
    "<method name=\"SecondaryActivate\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/></method>"
    "<method name=\"Scroll\"><arg type=\"i\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/></method>"
    "<signal name=\"NewIcon\"/><signal name=\"NewToolTip\"/><signal name=\"NewStatus\"><arg type=\"s\"/></signal>"
    "</interface><interface name=\"org.freedesktop.DBus.Properties\">"
    "<method name=\"Get\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/>"
    "<arg type=\"v\" direction=\"out\"/></method>"
    "<method name=\"GetAll\"><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"out\"/></method>"
    "</interface></node>";

static const char kMenuXml[] =
    "<node><interface name=\"com.canonical.dbusmenu\">"
    "<property name=\"Version\" type=\"u\" access=\"read\"/>"
    "<property name=\"TextDirection\" type=\"s\" access=\"read\"/>"
    "<property name=\"Status\" type=\"s\" access=\"read\"/>"
    "<property name=\"IconThemePath\" type=\"as\" access=\"read\"/>"
    "<method name=\"GetLayout\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/>"
    "<arg type=\"as\" direction=\"in\"/><arg type=\"u\" direction=\"out\"/>"
    "<arg type=\"(ia{sv}av)\" direction=\"out\"/></method>"
    "<method name=\"GetGroupProperties\"><arg type=\"ai\" direction=\"in\"/><arg type=\"as\" direction=\"in\"/>"
    "<arg type=\"a(ia{sv})\" direction=\"out\"/></method>"
    "<method name=\"GetProperty\"><arg type=\"i\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/>"
    "<arg type=\"v\" direction=\"out\"/></method>"
    "<method name=\"Event\"><arg type=\"i\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/>"
    "<arg type=\"v\" direction=\"in\"/><arg type=\"u\" direction=\"in\"/></method>"
    "<method name=\"EventGroup\"><arg type=\"a(isvu)\" direction=\"in\"/><arg type=\"ai\" direction=\"out\"/></method>"
    "<method name=\"AboutToShow\"><arg type=\"i\" direction=\"in\"/><arg type=\"b\" direction=\"out\"/></method>"
    "<method name=\"AboutToShowGroup\"><arg type=\"ai\" direction=\"in\"/><arg type=\"ai\" direction=\"out\"/>"
    "<arg type=\"ai\" direction=\"out\"/></method>"
    "<signal name=\"ItemsPropertiesUpdated\"><arg type=\"a(ia{sv})\"/><arg type=\"a(ias)\"/></signal>"
    "<signal name=\"LayoutUpdated\"><arg type=\"u\"/><arg type=\"i\"/></signal>"
    "<signal name=\"ItemActivationRequested\"><arg type=\"i\"/><arg type=\"u\"/></signal>"
    "</interface></node>";

/* One handler per object: properties, introspection and the methods of the tray item or its menu. */
static int obj_call(sd_bus_message *m, void *ud, sd_bus_error *e)
{
    int menu = ud != NULL;
    const char *iface = B.sd_bus_message_get_interface(m), *member = B.sd_bus_message_get_member(m);
    if (!iface || !member)
        return 0;
    if (!strcmp(iface, "org.freedesktop.DBus.Introspectable") && !strcmp(member, "Introspect"))
        return B.sd_bus_reply_method_return(m, "s", menu ? kMenuXml : kSniXml);
    if (!strcmp(iface, "org.freedesktop.DBus.Properties")) {
        const char *in, *name;
        sd_bus_message *r = NULL;
        if (!strcmp(member, "Get") && B.sd_bus_message_read(m, "ss", &in, &name) >= 0) {
            B.sd_bus_message_new_method_return(m, &r);
            if (prop_append(r, menu, name) < 0) {
                B.sd_bus_message_unref(r);
                return 0;
            }
        } else if (!strcmp(member, "GetAll") && B.sd_bus_message_read(m, "s", &in) >= 0) {
            B.sd_bus_message_new_method_return(m, &r);
            B.sd_bus_message_open_container(r, 'a', "{sv}");
            for (const char *const *p = menu ? kMenuProps : kSniProps; *p; p++) {
                B.sd_bus_message_open_container(r, 'e', "sv");
                B.sd_bus_message_append(r, "s", *p);
                prop_append(r, menu, *p);
                B.sd_bus_message_close_container(r);
            }
            B.sd_bus_message_close_container(r);
        } else {
            return 0;
        }
        int ret = B.sd_bus_send(NULL, r, NULL);
        B.sd_bus_message_unref(r);
        return ret < 0 ? ret : 1;
    }
    if (!menu) {  /* Activate, SecondaryActivate, ContextMenu, Scroll: the menu opens by itself (ItemIsMenu) */
        B.sd_bus_reply_method_return(m, "");
        return 1;
    }
    if (!strcmp(member, "GetLayout")) return m_get_layout(m, ud, e) < 0 ? -1 : 1;
    if (!strcmp(member, "GetGroupProperties")) return m_get_group(m, ud, e) < 0 ? -1 : 1;
    if (!strcmp(member, "GetProperty")) return m_get_property(m, ud, e) < 0 ? -1 : 1;
    if (!strcmp(member, "Event")) return m_event(m, ud, e) < 0 ? -1 : 1;
    if (!strcmp(member, "EventGroup")) return m_event_group(m, ud, e) < 0 ? -1 : 1;
    if (!strcmp(member, "AboutToShow")) return m_about_to_show(m, ud, e) < 0 ? -1 : 1;
    if (!strcmp(member, "AboutToShowGroup")) return m_about_to_show_group(m, ud, e) < 0 ? -1 : 1;
    return 0;
}

static char g_sniName[128];

static void sni_register(void)
{
    sd_bus_message *m = NULL;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    B.sd_bus_call_method(g_bus, "org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
                         "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem", &e, &m, "s", g_sniName);
    B.sd_bus_error_free(&e);
    if (m) B.sd_bus_message_unref(m);
}

static int on_owner_changed(sd_bus_message *m, void *ud, sd_bus_error *e)
{
    (void)ud;
    (void)e;
    const char *name, *old, *nw;
    if (B.sd_bus_message_read(m, "sss", &name, &old, &nw) >= 0 && !strcmp(name, "org.kde.StatusNotifierWatcher") && nw[0])
        sni_register();  /* the panel (re)started */
    return 0;
}

static void tray_start(void)
{
    if (!g_bus)
        return;
    static int menu_tag = 1;
    snprintf(g_sniName, sizeof g_sniName, "org.kde.StatusNotifierItem-%d-1", (int)getpid());
    B.sd_bus_add_object(g_bus, NULL, "/StatusNotifierItem", obj_call, NULL);
    B.sd_bus_add_object(g_bus, NULL, "/MenuBar", obj_call, &menu_tag);
    B.sd_bus_request_name(g_bus, g_sniName, 0);
    B.sd_bus_match_signal(g_bus, NULL, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                          "NameOwnerChanged", on_owner_changed, NULL);
    B.sd_bus_match_signal(g_bus, NULL, NULL, "/org/freedesktop/Notifications", "org.freedesktop.Notifications",
                          "ActionInvoked", on_action, NULL);
    sni_register();
}

/* ------------------------------------------------------------------ settings window */
#include "settings.h"

/* ------------------------------------------------------------------ main */
static int svc_connect(void)
{
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s", FR_SOCKET);
    if (s < 0 || connect(s, (struct sockaddr *)&sa, sizeof sa) < 0) {
        if (s >= 0)
            close(s);
        return -1;
    }
    return s;
}

static void svc_line(char *line)
{
    if (!strcmp(line, "R")) {  /* the service asks for the settings (this user took the screen) */
        layouts_detect();
        svc_send_exceptions();
    } else if (!strcmp(line, "Q")) {
        int idx = current_index();
        svc_send("C %d %d", idx, app_excluded());
    } else if (line[0] == 'S' && line[1] == ' ') {
        do_switch(atoi(line + 2));
    } else if (line[0] == 'F' && line[1] == ' ') {  /* let go of a key still held by the remote desktop program */
        int code = atoi(line + 2);
        if (R.dpy && R.XTestFakeKeyEvent && code > 0 && code < 248) {
            R.XTestFakeKeyEvent(R.dpy, (unsigned)code + 8, 0, 0);
            X.XFlush(R.dpy);
        }
    } else if (line[0] == 'L' && line[1] == ' ') {
        exceptions_ensure();
        FILE *f = fopen(g_exc, "a");
        if (f) {
            fprintf(f, "%s\n", line + 2);
            fclose(f);
        }
    }
}

static void svc_read(void)
{
    ssize_t r = recv(g_sock, g_sbuf + g_slen, sizeof g_sbuf - 1 - g_slen, MSG_DONTWAIT);
    if (r <= 0) {
        if (r == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
            close(g_sock);
            g_sock = -1;
            g_slen = 0;
        }
        return;
    }
    g_slen += (size_t)r;
    char *nl;
    while ((nl = memchr(g_sbuf, '\n', g_slen))) {
        *nl = 0;
        char line[1024];
        snprintf(line, sizeof line, "%s", g_sbuf);
        size_t used = (size_t)(nl - g_sbuf) + 1;
        memmove(g_sbuf, g_sbuf + used, g_slen - used);
        g_slen -= used;
        svc_line(line);
    }
}

static void on_signal(int s) { (void)s; g_quit = 1; }

int main(int argc, char **argv)
{
    const char *lang = getenv("LC_ALL");
    if (!lang || !*lang) lang = getenv("LC_MESSAGES");
    if (!lang || !*lang) lang = getenv("LANG");
    g_ru = lang && (!strncmp(lang, "ru", 2) || !strncmp(lang, "uk", 2) || !strncmp(lang, "be", 2) || !strncmp(lang, "kk", 2));
    int probe = 0, window = 0, window_auto = 1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--version")) {
            printf("fastrevers %s\n", LS_VERSION);
            return 0;
        }
        if (!strcmp(argv[i], "--render-settings") && i + 1 < argc)
            return settings_render(argv[i + 1]);
        if (!strcmp(argv[i], "--settings")) {
            window = 1;
            if (i + 1 < argc && atoi(argv[i + 1]) == (int)getppid())
                g_uiHelper = getppid();
            if (i + 2 < argc)
                window_auto = atoi(argv[i + 2]);
            break;
        }
        if (!strcmp(argv[i], "--probe"))
            probe = 1;
        if (!strcmp(argv[i], "--probe-remote")) {  /* for 10 s, prints the keys that remote desktop programs type */
            g_remotePrint = 1;
            int fd = is_wayland() || !x11_open() ? -1 : remote_open();
            printf("remote input devices: %d", fd < 0 ? -1 : R.n);
            for (int k = 0; k < (fd < 0 ? 0 : R.n); k++)
                printf(" %d", R.ids[k]);
            printf("\n");
            fflush(stdout);
            for (double end = now_ms() + 10000; fd >= 0 && now_ms() < end;) {
                struct pollfd p = {fd, POLLIN, 0};
                poll(&p, 1, 200);
                remote_read();
            }
            return fd < 0;
        }
    }
    if (probe) {  /* shows what FastRevers finds in this session; changes nothing */
        static const char *const names[] = {"none", "KDE", "GNOME", "X11", "Sway", "Hyprland", "Cinnamon", "manual"};
        dbus_load();
        layouts_detect();
        printf("desktop: %s, session: %s\nlayouts (%s):", getenv("XDG_CURRENT_DESKTOP") ? getenv("XDG_CURRENT_DESKTOP") : "?",
               is_wayland() ? "Wayland" : "X11", names[g_bk]);
        for (int i = 0; i < g_nlay; i++)
            printf(" %s=%s%s%s", g_lay[i].lang, g_lay[i].layout, g_lay[i].variant[0] ? "+" : "", g_lay[i].variant);
        printf("\nactive: %d\nfront program excluded: %d\n", current_index(), app_excluded());
        if (g_bk == BK_GNOME) {
            char mods[64];
            int key = 0;
            printf("switch shortcut: %s\n", gnome_shortcut(mods, sizeof mods, &key) ? mods : "none");
        }
        printf("D-Bus: %s, service socket: %s\n", g_bus ? "yes" : "no", access(FR_SOCKET, F_OK) == 0 ? "yes" : "no");
        return 0;
    }
    const char *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (xdg && *xdg)
        snprintf(g_dir, sizeof g_dir, "%s/fastrevers", xdg);
    else
        snprintf(g_dir, sizeof g_dir, "%s/.config/fastrevers", home ? home : ".");
    char parent[600];
    snprintf(parent, sizeof parent, "%s", g_dir);
    *strrchr(parent, '/') = 0;
    mkdir(parent, 0700);
    mkdir(g_dir, 0700);
    snprintf(g_settings, sizeof g_settings, "%s/settings.ini", g_dir);
    snprintf(g_exc, sizeof g_exc, "%s/exceptions.txt", g_dir);
    settings_load();
    exceptions_ensure();
    if (window)
        return settings_window(window_auto);
    /* one helper per user: a name in the abstract socket namespace, freed by the system when the helper ends */
    int lock = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un la;
    memset(&la, 0, sizeof la);
    la.sun_family = AF_UNIX;
    int ln = snprintf(la.sun_path + 1, sizeof la.sun_path - 1, "fastrevers-helper-%u", (unsigned)getuid());
    for (int tries = 0;; tries++) {
        if (bind(lock, (struct sockaddr *)&la, (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + ln)) == 0)
            break;
        if (tries == 20)
            return 0;  /* already running */
        struct timespec t = {0, 100000000L};
        nanosleep(&t, NULL);  /* the old helper may be just ending (an update, a restart) */
    }
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGUSR1, on_reload);
    signal(SIGUSR2, on_check_now);
    signal(SIGCHLD, SIG_DFL);

    dbus_load();
    tray_start();
    long long excTime = mtime_of(g_exc), setTime = mtime_of(g_settings);
    double started = now_ms(), lastTick = 0, lastConnect = -1e9;
    int asked = 0, warned = 0, remoteFd = -1;

    while (!g_quit) {
        double t = now_ms();
        if (g_sock < 0 && t - lastConnect > 3000) {
            lastConnect = t;
            g_sock = svc_connect();
            if (g_sock >= 0) {
                layouts_detect();
                svc_send_exceptions();
                if (!is_wayland())
                    remoteFd = remote_open();
            } else if (!warned && t - started > 15000) {
                warned = 1;
                notify(T("FastRevers не работает", "FastRevers is not running"),
                       T("Системная служба fastreversd не запущена. Переустановите FastRevers или выполните: "
                         "sudo systemctl enable --now fastrevers",
                         "The fastreversd system service is not running. Reinstall FastRevers or run: "
                         "sudo systemctl enable --now fastrevers"),
                       NULL);
            }
        }
        if (g_checkNow) {
            g_checkNow = 0;
            check_update(1);
        }
        if (t - lastTick > 3000 || g_reload) {
            g_reload = 0;
            lastTick = t;
            long long et = mtime_of(g_exc), st = mtime_of(g_settings);
            if (et != excTime) {
                excTime = et;
                svc_send_exceptions();
            }
            if (st != setTime) {  /* changed by hand or in the settings window */
                setTime = st;
                settings_load();
                svc_send_options();
                tray_changed();
            }
            int code;
            if ((code = child_done(&g_consentPid)) >= 0)
                consent_done(code);
            if ((code = child_done(&g_checkPid)) >= 0)
                check_update_done(code);
            if ((code = child_done(&g_settingsPid)) == FR_NO_WINDOW) {  /* no libraries for it: the file itself */
                settings_save();
                open_url(g_settings);
            }
            if (!asked && g_updOn < 0 && t - started > 4000) {
                asked = 1;
                ask_consent();
            }
            time_t now = time(NULL);
            if (g_updOn == 1 && t - started > 120000 && (now - g_updLast >= kUpdateEvery || now < g_updLast))
                check_update(0);
        }
        struct pollfd p[3];
        int np = 0, sockAt = -1;
        if (g_sock >= 0)
            p[sockAt = np++] = (struct pollfd){g_sock, POLLIN, 0};
        if (g_bus)
            p[np++] = (struct pollfd){B.sd_bus_get_fd(g_bus), (short)B.sd_bus_get_events(g_bus), 0};
        if (remoteFd >= 0)
            p[np++] = (struct pollfd){remoteFd, POLLIN, 0};
        poll(p, (nfds_t)np, 1000);
        if (remoteFd >= 0)
            remote_read();  /* before the service's questions: a key passed now is seen before the answer */
        if (sockAt >= 0 && (p[sockAt].revents & (POLLIN | POLLHUP | POLLERR)))
            svc_read();
        if (g_bus)
            while (B.sd_bus_process(g_bus, NULL) > 0) {}
    }
    return 0;
}
