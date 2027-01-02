/* fastreversd: the FastRevers system service for Linux (runs as root, started by systemd or another init).
 *
 * Why a service: under Wayland no ordinary program may see other programs' keys or type into them, and every
 * desktop does it differently under X11. The service works below the desktop, so it is the same everywhere:
 *   - it reads the keyboards (/dev/input/event*, read-only, nothing is grabbed or delayed);
 *   - it keeps only the keys of the current word in memory (at most 100), never writes or sends them;
 *   - when a word was typed in the wrong layout it erases it with Backspace, asks the session helper (fastrevers)
 *     to switch the layout and presses the same keys again through its own virtual keyboard (/dev/uinput), so the
 *     desktop itself turns them into the right letters.
 * The decision is the shared C core (core/ls_core.c), as on Windows and macOS. Letters for the decision come from
 * the desktop's own layouts (libxkbcommon, loaded if present) or from built-in standard tables.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "fr_verify.h"
#include "ls_core.h"
#include "proto.h"

#ifndef FR_PREFIX
#define FR_PREFIX "/opt/fastrevers"
#endif

enum { MAX_DEV = 48, MAX_KEYS = 100 };
static const double kTapMaxHold = 400, kDoubleTapGap = 400;  /* ms, as on Windows and macOS */
/* Keys from a remote desktop come over the network, late and unevenly: double Shift gets more time. */
static const double kTapMaxHoldRemote = 700, kDoubleTapGapRemote = 900;
static const double kRemoteRepeat = 400;  /* ms: a remote key held longer may have been repeated by the desktop */

/* ------------------------------------------------------------------ small helpers */
static int g_verbose;
static void logf_(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}
#define LOG(...) logf_(__VA_ARGS__)
#define DBG(...) do { if (g_verbose) logf_(__VA_ARGS__); } while (0)

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void sleep_ms(int ms)
{
    struct timespec t = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
}

static int bit_set(const unsigned long *bits, int n) { return (bits[n / (8 * sizeof(long))] >> (n % (8 * sizeof(long)))) & 1; }

/* ------------------------------------------------------------------ layouts and letters */
typedef struct {
    char lang[4];        /* en ru uk he xx */
    char layout[32];     /* xkb layout: us, ru, ua, il... */
    char variant[48];
    void *keymap;        /* struct xkb_keymap * */
} Layout;
static Layout g_lay[FR_MAX_LAYOUTS];
static int g_nlay;

/* libxkbcommon, loaded at run time: the service needs nothing installed beyond the C library. */
struct xkb_rule_names { const char *rules, *model, *layout, *variant, *options; };
static void *(*p_ctx_new)(int);
static void *(*p_keymap_new)(void *, const struct xkb_rule_names *, int);
static void (*p_keymap_unref)(void *);
static int (*p_syms_by_level)(void *, uint32_t, uint32_t, uint32_t, const uint32_t **);
static uint32_t (*p_to_utf32)(uint32_t);
static void *g_xkb;

static void xkb_load(void)
{
    void *h = dlopen("libxkbcommon.so.0", RTLD_NOW);
    if (!h) {
        LOG("libxkbcommon not found: standard layout tables are used");
        return;
    }
    p_ctx_new = (void *(*)(int))dlsym(h, "xkb_context_new");
    p_keymap_new = (void *(*)(void *, const struct xkb_rule_names *, int))dlsym(h, "xkb_keymap_new_from_names");
    p_keymap_unref = (void (*)(void *))dlsym(h, "xkb_keymap_unref");
    p_syms_by_level = (int (*)(void *, uint32_t, uint32_t, uint32_t, const uint32_t **))dlsym(h, "xkb_keymap_key_get_syms_by_level");
    p_to_utf32 = (uint32_t(*)(uint32_t))dlsym(h, "xkb_keysym_to_utf32");
    if (p_ctx_new && p_keymap_new && p_keymap_unref && p_syms_by_level && p_to_utf32)
        g_xkb = p_ctx_new(0);
}

/* Built-in standard layouts for the 34 letter and punctuation keys (US key order as in core/ls_core.c TAB_EN). */
static const int TAB_KEYS[34] = {KEY_GRAVE, KEY_Q, KEY_W, KEY_E, KEY_R, KEY_T, KEY_Y, KEY_U, KEY_I, KEY_O, KEY_P,
                                 KEY_LEFTBRACE, KEY_RIGHTBRACE, KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_H, KEY_J,
                                 KEY_K, KEY_L, KEY_SEMICOLON, KEY_APOSTROPHE, KEY_Z, KEY_X, KEY_C, KEY_V, KEY_B,
                                 KEY_N, KEY_M, KEY_COMMA, KEY_DOT, KEY_SLASH};
static const char *const TAB[4][2] = {
    {"`qwertyuiop[]asdfghjkl;'zxcvbnm,./", "~QWERTYUIOP{}ASDFGHJKL:\"ZXCVBNM<>?"},
    {"ёйцукенгшщзхъфывапролджэячсмитьбю.", "ЁЙЦУКЕНГШЩЗХЪФЫВАПРОЛДЖЭЯЧСМИТЬБЮ,"},
    {"'йцукенгшщзхїфівапролджєячсмитьбю.", "ʼЙЦУКЕНГШЩЗХЇФІВАПРОЛДЖЄЯЧСМИТЬБЮ,"},
    {";/'קראטוןםפ][שדגכעיחלךף,זסבהנמצתץ.", "~QWERTYUIOP}{ASDFGHJKL:\"ZXCVBNM><?"},
};
static ls_char g_tab[4][2][34];

static void tables_init(void)
{
    for (int l = 0; l < 4; l++)
        for (int s = 0; s < 2; s++)
            ls_from_utf8(TAB[l][s], strlen(TAB[l][s]), g_tab[l][s], 34);
}

static int lang_core(const char *lang)
{
    return !strcmp(lang, "uk") ? LS_LANG_UK : !strcmp(lang, "he") ? LS_LANG_HE : LS_LANG_RU;
}

/* The character one key gives in a layout; 0 if none. */
static ls_char key_char(int li, int code, int shift)
{
    Layout *L = &g_lay[li];
    if (L->keymap) {
        const uint32_t *syms;
        int n = p_syms_by_level(L->keymap, (uint32_t)code + 8, 0, shift ? 1 : 0, &syms);
        if (n > 0) {
            uint32_t c = p_to_utf32(syms[0]);
            return c && c < 0x10000 ? (ls_char)c : 0;
        }
        return 0;
    }
    int t = !strcmp(L->lang, "en") ? 0 : !strcmp(L->lang, "ru") ? 1 : !strcmp(L->lang, "uk") ? 2 : !strcmp(L->lang, "he") ? 3 : -1;
    if (code >= KEY_1 && code <= KEY_0 && !shift)
        return (ls_char)(code == KEY_0 ? '0' : '1' + code - KEY_1);
    if (t < 0)
        return 0;
    for (int i = 0; i < 34; i++)
        if (TAB_KEYS[i] == code)
            return g_tab[t][shift ? 1 : 0][i];
    return 0;
}

typedef struct { uint16_t code; uint8_t shift, caps; } Key;

/* CapsLock works like Shift on the letters of a layout: a key whose two levels are a lower and an upper letter. */
static ls_char render_key(int li, const Key *k)
{
    if (k->code == KEY_SPACE)
        return ' ';
    ls_char c0 = key_char(li, k->code, 0), c1 = key_char(li, k->code, 1);
    int letter = c0 && c1 && c0 != c1 && ls_lower(c1) == c0;
    int level = k->shift ^ (k->caps && letter);
    return level ? c1 : c0;
}

static int render(int li, const Key *keys, int n, ls_char *out)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        ls_char c = render_key(li, &keys[i]);
        if (c)
            out[m++] = c;
    }
    return m;
}

static void layouts_free(void)
{
    for (int i = 0; i < g_nlay; i++)
        if (g_lay[i].keymap)
            p_keymap_unref(g_lay[i].keymap);
    g_nlay = 0;
}

/* "Y en:us:- ru:ru:- ..." from the helper */
static void layouts_set(char *spec)
{
    layouts_free();
    for (char *tok = strtok(spec, " "); tok && g_nlay < FR_MAX_LAYOUTS; tok = strtok(NULL, " ")) {
        Layout *L = &g_lay[g_nlay];
        memset(L, 0, sizeof *L);
        char *a = strchr(tok, ':'), *b = a ? strchr(a + 1, ':') : NULL;
        if (!a || !b)
            continue;
        *a = *b = 0;
        snprintf(L->lang, sizeof L->lang, "%s", tok);
        snprintf(L->layout, sizeof L->layout, "%s", a + 1);
        snprintf(L->variant, sizeof L->variant, "%s", strcmp(b + 1, "-") ? b + 1 : "");
        if (g_xkb) {
            struct xkb_rule_names names = {NULL, "pc105", L->layout, L->variant, NULL};
            L->keymap = p_keymap_new(g_xkb, &names, 0);
        }
        g_nlay++;
    }
    DBG("%d layouts", g_nlay);
}

/* ------------------------------------------------------------------ virtual keyboard */
static int g_ui = -1;

static int uinput_open(void)
{
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0)
        return -1;
    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_SYN);
    for (int k = 1; k < 249; k++)
        ioctl(fd, UI_SET_KEYBIT, k);
    struct uinput_setup us;
    memset(&us, 0, sizeof us);
    us.id.bustype = BUS_VIRTUAL;
    us.id.vendor = 0x4652;  /* "FR" */
    us.id.product = 0x0001;
    snprintf(us.name, UINPUT_MAX_NAME_SIZE, "%s", FR_VIRTUAL_NAME);
    if (ioctl(fd, UI_DEV_SETUP, &us) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void emit(int type, int code, int value)
{
    struct input_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = (unsigned short)type;
    ev.code = (unsigned short)code;
    ev.value = value;
    if (write(g_ui, &ev, sizeof ev) < 0) { /* nothing to do */ }
}

static void press(int code, int down)
{
    emit(EV_KEY, code, down);
    emit(EV_SYN, SYN_REPORT, 0);
    sleep_ms(2);
}

static void tap(int code, int shift)
{
    if (shift)
        press(KEY_LEFTSHIFT, 1);
    press(code, 1);
    press(code, 0);
    if (shift)
        press(KEY_LEFTSHIFT, 0);
}

/* ------------------------------------------------------------------ the session helpers */
/* Each logged-in user has a helper connected; only the one of the user at the screen (seat0) is used. Its
 * layouts, options and exceptions are loaded here; when another user takes the screen, theirs are asked for. */
enum { MAX_AGENTS = 8 };
typedef struct {
    int fd;
    uid_t uid;
    double since;
    size_t len;
    char buf[65536];
} Agent;
static Agent g_ag[MAX_AGENTS];
static int g_nag, g_cur = -1;  /* g_cur: the helper whose settings are loaded */
static int g_optAuto = 1, g_optShift = 1, g_optBackUndo = 0, g_optTwoCaps = 1;
static int g_lastOther = -1;   /* the non-English layout used last: the pair for English */

static int (*p_seat_active)(const char *, char **, uid_t *);
static void login_load(void)
{
    void *h = dlopen("libsystemd.so.0", RTLD_NOW);
    if (!h)
        h = dlopen("libelogind.so.0", RTLD_NOW);
    if (h)
        p_seat_active = (int (*)(const char *, char **, uid_t *))dlsym(h, "sd_seat_get_active");
}

/* uid of the user at the screen; -1 if the system does not say (no logind: a container, a test) */
static long active_uid(void)
{
    uid_t uid;
    char *session = NULL;
    if (!p_seat_active || p_seat_active("seat0", &session, &uid) < 0)
        return -1;
    free(session);
    return (long)uid;
}

static void state_clear(void)
{
    layouts_free();
    ls_exc_reset();
    g_optAuto = g_optShift = g_optTwoCaps = 1;
    g_optBackUndo = 0;
    g_lastOther = -1;
}

static void agent_drop(int i)
{
    close(g_ag[i].fd);
    if (i == g_cur) {
        g_cur = -1;
        state_clear();
    } else if (g_cur == g_nag - 1) {
        g_cur = i;  /* the last one moves into the freed place */
    }
    g_ag[i] = g_ag[--g_nag];
}

static int agent_write(int i, const char *fmt, ...)
{
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line - 1, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= (int)sizeof line - 1)
        return 0;
    line[n++] = '\n';
    if (send(g_ag[i].fd, line, (size_t)n, MSG_NOSIGNAL | MSG_DONTWAIT) != n) {
        agent_drop(i);
        return 0;
    }
    return 1;
}

static void run_update(void)
{
    pid_t p = fork();
    if (p == 0) {
        setsid();
        execl(FR_PREFIX "/fastrevers-update", "fastrevers-update", (char *)NULL);
        _exit(127);
    }
}

static int agent_pick(void);
static void queue_key(int code, int value, int remote);

/* Lines a helper sends on its own; settings count only from the helper in use. */
static void agent_line(int i, char *line)
{
    if (!strcmp(line, "U")) {
        long a = active_uid();
        if (a < 0 || a == (long)g_ag[i].uid)
            run_update();
        return;
    }
    if (line[0] == 'K' && line[1] == ' ') {  /* a key typed through a remote desktop program (see agent.c) */
        int code = -1, value = -1;
        if (agent_pick() == i && sscanf(line + 2, "%d %d", &code, &value) == 2 && code > 0 && code <= KEY_MAX &&
            value >= 0 && value <= 2)
            queue_key(code, value, 1);
        return;
    }
    if (i != g_cur)
        return;
    if (line[0] == 'Y' && line[1] == ' ')
        layouts_set(line + 2);
    else if (line[0] == 'T' && line[1] == ' ')
        sscanf(line + 2, "%d %d %d %d", &g_optAuto, &g_optShift, &g_optBackUndo, &g_optTwoCaps);
    else if (!strcmp(line, "E"))
        ls_exc_reset();
    else if (line[0] == 'W' && line[1] == ' ')
        ls_exc_load(line + 2, strlen(line + 2));
}

static int agent_next_line(int i, char *out, size_t cap)
{
    Agent *a = &g_ag[i];
    char *nl = memchr(a->buf, '\n', a->len);
    if (!nl)
        return 0;
    size_t n = (size_t)(nl - a->buf);
    if (n >= cap)
        n = cap - 1;
    memcpy(out, a->buf, n);
    out[n] = 0;
    size_t used = (size_t)(nl - a->buf) + 1;
    memmove(a->buf, a->buf + used, a->len - used);
    a->len -= used;
    return 1;
}

/* Reads what the helper sent; 0 if it disconnected (and was dropped). */
static int agent_fill(int i)
{
    Agent *a = &g_ag[i];
    if (a->len >= sizeof a->buf) {
        agent_drop(i);
        return 0;
    }
    ssize_t r = recv(a->fd, a->buf + a->len, sizeof a->buf - a->len, MSG_DONTWAIT);
    if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
        agent_drop(i);
        return 0;
    }
    if (r > 0)
        a->len += (size_t)r;
    return 1;
}

static void agent_drain(int i)
{
    char line[8192];
    while (i < g_nag && agent_next_line(i, line, sizeof line))
        agent_line(i, line);
}

static void agent_add(int fd, uid_t uid)
{
    for (int i = 0; i < g_nag; i++)
        if (g_ag[i].uid == uid) {  /* the same user's helper restarted: the new one replaces it */
            agent_drop(i);
            break;
        }
    if (g_nag == MAX_AGENTS) {
        close(fd);
        return;
    }
    Agent *a = &g_ag[g_nag];
    a->fd = fd;
    a->uid = uid;
    a->since = now_ms();
    a->len = 0;
    g_nag++;
}

/* The helper of the user at the screen, with its settings loaded; -1 if there is none. */
static int agent_pick(void)
{
    long uid = active_uid();
    int best = -1;
    for (int i = 0; i < g_nag; i++)
        if ((uid < 0 || g_ag[i].uid == (uid_t)uid) && (best < 0 || g_ag[i].since > g_ag[best].since))
            best = i;
    if (best != g_cur) {
        state_clear();
        g_cur = best;
        if (best >= 0 && !agent_write(best, "R"))  /* "send me your layouts, options and exceptions" */
            return -1;
    }
    return g_cur;
}

/* Sends a request to the helper in use and waits for the answer line starting with one of the given letters. */
static int agent_ask(const char *req, const char *answers, char *out, size_t cap, int timeout_ms)
{
    int i = agent_pick();
    if (i < 0 || !agent_write(i, "%s", req))
        return 0;
    double until = now_ms() + timeout_ms;
    char line[8192];
    while (i == g_cur) {
        while (agent_next_line(i, line, sizeof line)) {
            if (line[0] && strchr(answers, line[0]) && (line[1] == ' ' || !strcmp(line, "OK"))) {
                snprintf(out, cap, "%s", line);
                return 1;
            }
            agent_line(i, line);
        }
        int left = (int)(until - now_ms());
        if (left <= 0)
            return 0;
        struct pollfd p = {g_ag[i].fd, POLLIN, 0};
        if (poll(&p, 1, left) <= 0 || !agent_fill(i))
            return 0;
    }
    return 0;
}

static void agent_send(const char *fmt, const char *arg)
{
    if (g_cur >= 0)
        agent_write(g_cur, fmt, arg);
}

/* Active layout index and whether the program in front is excluded; -1 if unknown. */
static int current_layout(int *excluded)
{
    char r[64];
    int idx = -1, ex = 0;
    if (!agent_ask("Q", "C", r, sizeof r, 300) || sscanf(r + 2, "%d %d", &idx, &ex) < 1)
        return -1;
    if (excluded)
        *excluded = ex;
    return idx >= 0 && idx < g_nlay ? idx : -1;
}

static int is_other(int i) { return i >= 0 && i < g_nlay && strcmp(g_lay[i].lang, "en") && strcmp(g_lay[i].lang, "xx"); }

/* The English layout and the other one of the pair (as FindLayouts on Windows). */
static void find_pair(int cur, int *en, int *other)
{
    *en = *other = -1;
    for (int i = 0; i < g_nlay; i++) {
        if (!strcmp(g_lay[i].lang, "en") && *en < 0)
            *en = i;
        if (is_other(i) && *other < 0)
            *other = i;
    }
    if (is_other(g_lastOther))
        *other = g_lastOther;
    if (cur >= 0 && !strcmp(g_lay[cur].lang, "en"))
        *en = cur;
    if (is_other(cur))
        *other = g_lastOther = cur;
}

static int switch_layout(int idx)
{
    char r[256];
    char req[32];
    snprintf(req, sizeof req, "S %d", idx);
    if (!agent_ask(req, "OP", r, sizeof r, 1500))
        return 0;
    if (r[0] == 'P') {  /* "P 125 57 1": hold the modifiers, tap the key count times */
        char mods[128] = "";
        int key = 0, count = 1;
        if (sscanf(r + 2, "%127s %d %d", mods, &key, &count) < 2 || key <= 0 || key > 248 || count < 1 || count > 8)
            return 0;
        int m[4], nm = 0;
        if (strcmp(mods, "-"))
            for (char *t = strtok(mods, "+"); t && nm < 4; t = strtok(NULL, "+"))
                m[nm++] = atoi(t);
        for (int i = 0; i < nm; i++)
            press(m[i], 1);
        for (int i = 0; i < count; i++) {
            press(key, 1);
            press(key, 0);
        }
        for (int i = nm - 1; i >= 0; i--)
            press(m[i], 0);
        for (int t = 0; t < 15; t++) {  /* wait until the desktop shows the new layout */
            sleep_ms(20);
            if (current_layout(NULL) == idx)
                return 1;
        }
        return 1;
    }
    return 1;
}

/* ------------------------------------------------------------------ typing tracker */
static Key g_buf[MAX_KEYS + 1];
static int g_len;
static int g_bufLayout = -1;            /* layout the word is shown in after our own fix */
static char g_lastAuto[MAX_KEYS * 4];   /* the word before the last auto-fix: learned if the user undoes it */
static int g_caps, g_capsDown;
static int g_shiftDown[2], g_shiftClean;
static double g_shiftDownAt, g_lastTap;
static int g_ctrl, g_alt, g_meta;       /* held counts over all keyboards */

static void clear_buf(void)
{
    g_len = 0;
    g_bufLayout = -1;
    g_lastAuto[0] = 0;
}

static int ends_with_space(void) { return g_len > 0 && g_buf[g_len - 1].code == KEY_SPACE; }

static void push_key(int code, int shift)
{
    if (g_len < MAX_KEYS)
        g_buf[g_len++] = (Key){(uint16_t)code, (uint8_t)shift, (uint8_t)g_caps};
}

static int is_char_key(int c)
{
    return (c >= KEY_1 && c <= KEY_EQUAL) || (c >= KEY_Q && c <= KEY_RIGHTBRACE) || (c >= KEY_A && c <= KEY_GRAVE) ||
           c == KEY_BACKSLASH || (c >= KEY_Z && c <= KEY_SLASH) || c == KEY_102ND;
}

/* Key events read but not handled yet (in the order they came). */
enum { MAX_QUEUE = 1024 };
typedef struct { uint16_t code; uint8_t remote; int32_t value; double t; } QEvent;
static QEvent g_q[MAX_QUEUE];
static int g_qhead, g_qlen;
static int typed_meanwhile(void);
static void release_held(void);

static void queue_key(int code, int value, int remote)
{
    if (g_qlen < MAX_QUEUE)
        g_q[g_qlen++] = (QEvent){(uint16_t)code, (uint8_t)remote, value, now_ms()};
}

/* Erase erase characters, switch to layout to, type the keys again. Not done (returns 0) when the user already
 * typed on: the Backspaces would erase the new letters. */
static int retype(int erase, const Key *keys, int n, int to)
{
    release_held();
    if (typed_meanwhile())
        return 0;
    for (int i = 0; i < erase; i++)
        tap(KEY_BACKSPACE, 0);
    if (!switch_layout(to))
        LOG("could not switch the layout");
    for (int i = 0; i < n; i++)
        tap(keys[i].code, keys[i].shift);
    return 1;
}

static void to_lower_utf8(const ls_char *s, int n, char *out, size_t cap)
{
    ls_char t[MAX_KEYS + 1];
    memcpy(t, s, (size_t)n * sizeof(ls_char));
    ls_lower_str(t, n);
    int m = ls_to_utf8(t, n, out, (int)cap - 1);
    out[m < 0 ? 0 : m] = 0;
}

/* Space after a word: fix it when the core says it was typed in the wrong layout. */
static void try_auto(void)
{
    int excluded = 0, cur = current_layout(&excluded);
    if (cur < 0 || excluded)
        return;
    if (g_bufLayout >= 0)
        cur = g_bufLayout;
    int en, other;
    find_pair(cur, &en, &other);
    if (en < 0 || other < 0 || (cur != en && cur != other))
        return;
    int cur_is_en = cur == en, alt = cur_is_en ? other : en;
    ls_char t_cur[MAX_KEYS + 1], t_alt[MAX_KEYS + 1];
    int n_cur = render(cur, g_buf, g_len, t_cur), n_alt = render(alt, g_buf, g_len, t_alt);
    const ls_char *e = cur_is_en ? t_cur : t_alt, *x = cur_is_en ? t_alt : t_cur;
    int ne = cur_is_en ? n_cur : n_alt, nx = cur_is_en ? n_alt : n_cur;
    if (!ls_should_switch_lang(e, ne, x, nx, cur_is_en, lang_core(g_lay[other].lang)))
        return;
    Key keys[MAX_KEYS + 1];
    memcpy(keys, g_buf, (size_t)g_len * sizeof(Key));
    keys[g_len] = (Key){KEY_SPACE, 0, 0};
    if (!retype(n_cur + 1, keys, g_len + 1, alt))  /* the Space already reached the program */
        return;
    to_lower_utf8(t_cur, n_cur, g_lastAuto, sizeof g_lastAuto);
    push_key(KEY_SPACE, 0);
    g_bufLayout = alt;
}

static int lower_letter(ls_char c) { return (c >= 'a' && c <= 'z') || (c >= 0x430 && c <= 0x45F) || c == 0x491; }

/* Space after a word like "HEllo": retyped as "Hello". Returns 1 when fixed. */
static int try_two_caps(void)
{
    int excluded = 0, cur = current_layout(&excluded);
    if (cur < 0 || excluded)
        return 0;
    if (g_bufLayout >= 0)
        cur = g_bufLayout;
    ls_char t[MAX_KEYS + 1], low[MAX_KEYS + 1];
    int n = render(cur, g_buf, g_len, t);
    if (n != g_len || n < 4)
        return 0;
    memcpy(low, t, (size_t)n * sizeof(ls_char));
    ls_lower_str(low, n);
    for (int i = 0; i < n; i++) {
        if (!lower_letter(low[i]))
            return 0;
        if ((i < 2) != (low[i] != t[i]))  /* exactly two capitals, then only small letters */
            return 0;
    }
    if (ls_exc_has_word(low, n))
        return 0;
    Key keys[MAX_KEYS + 1];
    memcpy(keys, g_buf, (size_t)g_len * sizeof(Key));
    keys[1].shift = (uint8_t)g_caps;  /* a small letter: Shift only when Caps Lock is on */
    keys[g_len] = (Key){KEY_SPACE, 0, 0};
    if (!retype(n + 1, keys, g_len + 1, cur))
        return 0;
    g_buf[1].shift = keys[1].shift;
    push_key(KEY_SPACE, 0);
    return 1;
}

/* Pause / double Shift: retype the last word in the other layout (again: back). */
static void manual_convert(void)
{
    int any = 0;
    for (int i = 0; i < g_len; i++)
        any |= g_buf[i].code != KEY_SPACE;
    if (!any)
        return;  /* fixing selected text is not available on Linux */
    int cur = current_layout(NULL);
    if (g_bufLayout >= 0)
        cur = g_bufLayout;
    if (cur < 0)
        return;
    int en, other;
    find_pair(cur, &en, &other);
    int next = cur == en ? other : en;
    if (next < 0 || next == cur)
        return;
    ls_char t[MAX_KEYS + 1];
    int n = render(cur, g_buf, g_len, t);
    char learn[sizeof g_lastAuto];
    snprintf(learn, sizeof learn, "%s", g_lastAuto);
    if (!retype(n, g_buf, g_len, next))
        return;
    if (learn[0]) {  /* undoing an auto-fix teaches FastRevers the word */
        ls_char w[MAX_KEYS + 1];
        int wn = ls_from_utf8(learn, strlen(learn), w, MAX_KEYS);
        ls_exc_add_word(w, wn);
        agent_send("L %s", learn);
    }
    g_lastAuto[0] = 0;
    g_bufLayout = next;
}

static void on_key(int code, int value, int remote, double t)
{
    int down = value != 0;
    if (code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL) { g_ctrl += down && value == 1 ? 1 : !down ? -1 : 0; if (g_ctrl < 0) g_ctrl = 0; }
    if (code == KEY_LEFTALT || code == KEY_RIGHTALT) { g_alt += down && value == 1 ? 1 : !down ? -1 : 0; if (g_alt < 0) g_alt = 0; }
    if (code == KEY_LEFTMETA || code == KEY_RIGHTMETA) { g_meta += down && value == 1 ? 1 : !down ? -1 : 0; if (g_meta < 0) g_meta = 0; }
    if (code == KEY_CAPSLOCK) {
        if (value == 1 && !g_capsDown)
            g_caps = !g_caps;
        g_capsDown = down;
        if (value == 1)
            clear_buf();  /* CapsLock also switches layouts on some desktops */
        return;
    }
    if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT) {
        int side = code == KEY_RIGHTSHIFT;
        if (value == 1) {
            if (!g_shiftDown[side]) {
                g_shiftDown[side] = 1;
                g_shiftClean = !g_shiftDown[1 - side] && !g_ctrl && !g_alt && !g_meta;
                g_shiftDownAt = t;
            }
        } else if (value == 0) {
            g_shiftDown[side] = 0;
            int is_tap = g_shiftClean && t - g_shiftDownAt <= (remote ? kTapMaxHoldRemote : kTapMaxHold);
            g_shiftClean = 0;
            if (is_tap && g_optShift) {
                if (g_lastTap > 0 && t - g_lastTap <= (remote ? kDoubleTapGapRemote : kDoubleTapGap)) {
                    g_lastTap = 0;
                    manual_convert();
                } else {
                    g_lastTap = t;
                }
            } else {
                g_lastTap = 0;
            }
        }
        return;
    }
    static double remoteDown[256];
    if (remote && code < 256) {
        if (value == 1)
            remoteDown[code] = t;
        else if (!down && is_char_key(code) && t - remoteDown[code] > kRemoteRepeat)
            clear_buf();  /* the desktop repeats a held key without telling us: what is on the screen is unknown */
    }
    if (!down)
        return;
    g_shiftClean = 0;
    g_lastTap = 0;
    switch (code) {
    case KEY_LEFTCTRL: case KEY_RIGHTCTRL: case KEY_LEFTALT: case KEY_RIGHTALT:
    case KEY_LEFTMETA: case KEY_RIGHTMETA:
        if (value == 1)
            clear_buf();  /* shortcuts, and the layout switch keys of most desktops */
        return;
    case KEY_PAUSE:
        if (value == 1 && !g_ctrl && !g_alt && !g_meta && !g_shiftDown[0] && !g_shiftDown[1])
            manual_convert();
        return;
    }
    if (g_ctrl || g_alt || g_meta) {
        clear_buf();
        return;
    }
    int shift = g_shiftDown[0] || g_shiftDown[1];
    if (code == KEY_BACKSPACE) {
        if (g_optBackUndo && g_lastAuto[0] && ends_with_space()) {
            /* Backspace right after an auto-fix: it erased the Space, the word comes back as typed */
            g_len--;
            manual_convert();
            return;
        }
        if (g_len)
            g_len--;
        g_lastAuto[0] = 0;
        return;
    }
    if (code == KEY_SPACE) {
        if (!g_len)
            return;
        if (!ends_with_space() && g_optAuto && g_nag > 0) {
            Key *k = g_buf;
            int any = 0;
            for (int i = 0; i < g_len; i++)
                any |= k[i].code != KEY_SPACE;
            if (any) {
                int before = g_len;
                try_auto();
                if (g_len != before)
                    return;  /* fixed; the Space is in the buffer */
            }
        }
        if (!ends_with_space() && g_optTwoCaps && try_two_caps())
            return;
        push_key(KEY_SPACE, 0);
        return;
    }
    if (is_char_key(code)) {
        if (ends_with_space() || g_len >= MAX_KEYS)
            clear_buf();  /* a new word */
        g_lastAuto[0] = 0;
        g_bufLayout = -1;
        push_key(code, shift);
        return;
    }
    clear_buf();  /* arrows, Tab, Enter, Delete...: the caret moved or the word ended */
}

/* ------------------------------------------------------------------ input devices */
typedef struct { int fd; char path[64]; } Dev;
static Dev g_dev[MAX_DEV];
static int g_ndev;

/* What sysfs says about /dev/input/eventN without opening it: 1 = a keyboard or pointer, 0 = something else,
 * -1 = unknown. Opening some devices is slow: the accelerometer of HP laptops (lis3lv02d) calibrates for about
 * 17 s in the kernel on every open, so only keyboards and pointers are opened. */
static int dev_sysfs_kind(const char *path)
{
    const char *base = strrchr(path, '/');
    char sys[128], line[1024];
    snprintf(sys, sizeof sys, "/sys/class/input/%s/device/capabilities/key", base ? base + 1 : path);
    FILE *f = fopen(sys, "r");
    if (!f)
        return -1;
    int ok = fgets(line, sizeof line, f) != NULL;
    fclose(f);
    if (!ok)
        return -1;
    /* hex words, the most significant first, each one kernel "long" */
    unsigned long words[(KEY_MAX + 1) / (8 * sizeof(long)) + 1];
    int n = 0;
    memset(words, 0, sizeof words);
    for (char *t = strtok(line, " \n"); t && n < (int)(sizeof words / sizeof words[0]); t = strtok(NULL, " \n"))
        words[n++] = strtoul(t, NULL, 16);
    unsigned long bits[sizeof words / sizeof words[0]];
    memset(bits, 0, sizeof bits);
    for (int i = 0; i < n; i++)
        bits[i] = words[n - 1 - i];
    int keyboard = bit_set(bits, KEY_A) && bit_set(bits, KEY_Z) && bit_set(bits, KEY_SPACE);
    int pointer = bit_set(bits, BTN_LEFT) || bit_set(bits, BTN_TOUCH);
    return keyboard || pointer;
}

static int dev_open(const char *path)
{
    for (int i = 0; i < g_ndev; i++)
        if (!strcmp(g_dev[i].path, path))
            return 0;
    if (g_ndev >= MAX_DEV)
        return 0;
    if (dev_sysfs_kind(path) == 0)
        return 0;
    int fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);  /* written only to let go of a held key: release_held() */
    if (fd < 0)
        fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return 0;
    char name[256] = "";
    ioctl(fd, EVIOCGNAME(sizeof name), name);
    unsigned long keys[(KEY_MAX + 1) / (8 * sizeof(long)) + 1];
    memset(keys, 0, sizeof keys);
    ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
    int keyboard = bit_set(keys, KEY_A) && bit_set(keys, KEY_Z) && bit_set(keys, KEY_SPACE);
    int pointer = bit_set(keys, BTN_LEFT) || bit_set(keys, BTN_TOUCH);
    if (!strcmp(name, FR_VIRTUAL_NAME) || (!keyboard && !pointer)) {
        close(fd);
        return 0;
    }
    g_dev[g_ndev].fd = fd;
    snprintf(g_dev[g_ndev].path, sizeof g_dev[g_ndev].path, "%s", path);
    g_ndev++;
    DBG("watching %s (%s)", path, name);
    return 1;
}

static void dev_scan(void)
{
    DIR *d = opendir("/dev/input");
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (strncmp(e->d_name, "event", 5))
            continue;
        char path[64];
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        dev_open(path);
    }
    closedir(d);
}

static void dev_remove(int i)
{
    close(g_dev[i].fd);
    g_dev[i] = g_dev[--g_ndev];
}

/* Reads a device's key events into the queue. */
static void dev_read(int i)
{
    struct input_event ev[64];
    for (;;) {
        ssize_t r = read(g_dev[i].fd, ev, sizeof ev);
        if (r < 0) {
            if (errno == ENODEV)
                dev_remove(i);
            return;
        }
        int n = (int)(r / sizeof ev[0]);
        for (int j = 0; j < n; j++)
            if (ev[j].type == EV_KEY)
                queue_key(ev[j].code, ev[j].value, 0);
        if (n < 64)
            return;
    }
}

/* The fix is typed while the user still holds the key that caused it (Space). The desktop counts a key held on any
 * keyboard as pressed, so our own press of the same key would be lost: "как дела" came out as "какдела". The held
 * keys are therefore released first: on a real keyboard through its device, on a remote one by the helper. */
static uint8_t g_held[256];  /* 1: on a real keyboard, 2: typed remotely */

static void held_track(const QEvent *e)
{
    if (e->code < 256 && e->code != KEY_LEFTSHIFT && e->code != KEY_RIGHTSHIFT)
        g_held[e->code] = !e->value ? 0 : e->remote ? 2 : 1;
}

static void read_all(void)
{
    for (int i = g_ndev - 1; i >= 0; i--)
        dev_read(i);
    if (g_cur >= 0 && agent_fill(g_cur))  /* keys passed by the helper (remote desktop) */
        agent_drain(g_cur);
}

static int still_held(int code)
{
    for (int k = g_qhead; k < g_qlen; k++)
        if (g_q[k].code == code && !g_q[k].value)
            return 0;
    return 1;
}

static void release_held(void)
{
    read_all();
    for (int c = 1; c < 256; c++) {
        if (!g_held[c] || !(is_char_key(c) || c == KEY_SPACE || c == KEY_BACKSPACE) || !still_held(c))
            continue;
        if (g_held[c] == 2) {
            char code[8];
            snprintf(code, sizeof code, "%d", c);
            agent_send("F %s", code);
        } else {
            struct input_event ev[2];
            memset(ev, 0, sizeof ev);
            ev[0].type = EV_KEY;
            ev[0].code = (unsigned short)c;
            ev[1].type = EV_SYN;
            for (int i = 0; i < g_ndev; i++) {
                unsigned long down[KEY_MAX / (8 * sizeof(long)) + 1] = {0};
                if ((ioctl(g_dev[i].fd, EVIOCGKEY(sizeof down), down) < 0 || bit_set(down, c)) &&
                    write(g_dev[i].fd, ev, sizeof ev) < 0) { /* the wait below covers it */ }
            }
        }
        for (double until = now_ms() + 250; still_held(c) && now_ms() < until;) {  /* or the user lets it go */
            sleep_ms(2);
            read_all();
        }
    }
}

/* Reads every device now: called right before typing, to see whether the user typed on meanwhile. */
static int typed_meanwhile(void)
{
    read_all();
    for (int k = g_qhead; k < g_qlen; k++)
        if (g_q[k].value != 0 && g_q[k].code != KEY_LEFTSHIFT && g_q[k].code != KEY_RIGHTSHIFT)
            return 1;
    return 0;
}

static void queue_run(void)
{
    while (g_qhead < g_qlen) {
        QEvent e = g_q[g_qhead++];
        held_track(&e);
        if (e.code == BTN_LEFT || e.code == BTN_RIGHT || e.code == BTN_MIDDLE || e.code == BTN_TOUCH) {
            if (e.value == 1)
                clear_buf();  /* a click moves the caret */
        } else if (e.code < 256) {
            on_key(e.code, e.value, e.remote, e.t);
        }
    }
    g_qhead = g_qlen = 0;
}

/* ------------------------------------------------------------------ main */
static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

int main(int argc, char **argv)
{
    const char *sock_path = FR_SOCKET, *test_in = NULL, *test_out = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--version")) {
            printf("fastreversd %s\n", LS_VERSION);
            return 0;
        } else if (!strcmp(argv[i], "--verify-update") && i + 4 < argc) {
            /* for fastrevers-update: VERSION FILE SHA256 SIGNATURE; 0 if signed with the update key */
            return fr_update_signed(argv[i + 1], argv[i + 2], argv[i + 3], argv[i + 4]) ? 0 : 1;
        } else if (!strcmp(argv[i], "--verbose")) {
            g_verbose = 1;
        } else if (!strcmp(argv[i], "--socket") && i + 1 < argc) {
            sock_path = argv[++i];
        } else if (!strcmp(argv[i], "--test-io") && i + 2 < argc) {
            /* tests without root: key events come from one pipe and the typed ones go to another */
            test_in = argv[++i];
            test_out = argv[++i];
        }
    }
    setvbuf(stderr, NULL, _IOLBF, 0);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);
    tables_init();
    xkb_load();
    login_load();

    g_ui = test_out ? open(test_out, O_RDWR | O_CLOEXEC) : uinput_open();
    if (g_ui < 0) {
        LOG("cannot create the virtual keyboard (/dev/uinput): %s", strerror(errno));
        return 1;
    }
    int ls = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s", sock_path);
    unlink(sock_path);
    if (ls < 0 || bind(ls, (struct sockaddr *)&sa, sizeof sa) < 0 || listen(ls, 4) < 0) {
        LOG("cannot listen on %s: %s", sock_path, strerror(errno));
        return 1;
    }
    chmod(sock_path, 0666);  /* any user's helper may connect; only the user at the screen is helped */
    int in = -1;
    if (test_in) {
        g_dev[0].fd = open(test_in, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        snprintf(g_dev[0].path, sizeof g_dev[0].path, "test");
        g_ndev = g_dev[0].fd >= 0;
    } else {
        in = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (in >= 0)
            inotify_add_watch(in, "/dev/input", IN_CREATE | IN_ATTRIB);
        dev_scan();
    }
    LOG("fastreversd %s: %d input devices", LS_VERSION, g_ndev);

    while (!g_stop) {
        struct pollfd p[MAX_DEV + MAX_AGENTS + 2];
        int np = 0, nag = g_nag, ndev = g_ndev;
        p[np++] = (struct pollfd){ls, POLLIN, 0};
        p[np++] = (struct pollfd){in, POLLIN, 0};
        for (int i = 0; i < nag; i++)
            p[np++] = (struct pollfd){g_ag[i].fd, POLLIN, 0};
        for (int i = 0; i < ndev; i++)
            p[np++] = (struct pollfd){g_dev[i].fd, POLLIN, 0};
        if (poll(p, (nfds_t)np, 5000) < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (p[0].revents & POLLIN) {
            int c = accept4(ls, NULL, NULL, SOCK_CLOEXEC);
            if (c >= 0) {
                struct ucred cr;
                socklen_t cl = sizeof cr;
                if (getsockopt(c, SOL_SOCKET, SO_PEERCRED, &cr, &cl) < 0) {
                    close(c);
                } else {
                    agent_add(c, cr.uid);
                    DBG("helper connected, uid %u", (unsigned)cr.uid);
                }
            }
        }
        if (in >= 0 && (p[1].revents & POLLIN)) {
            char buf[4096];
            while (read(in, buf, sizeof buf) > 0) {}
            sleep_ms(50);  /* let udev set the permissions of the new device */
            dev_scan();
        }
        /* helpers: by fd, since the list may change while lines are handled */
        for (int k = 0; k < nag; k++) {
            if (!(p[2 + k].revents & (POLLIN | POLLHUP | POLLERR)))
                continue;
            for (int i = 0; i < g_nag; i++)
                if (g_ag[i].fd == p[2 + k].fd) {
                    if (agent_fill(i))
                        agent_drain(i);
                    break;
                }
        }
        for (int k = ndev - 1; k >= 0; k--) {
            short ev = p[2 + nag + k].revents;
            if (k < g_ndev && g_dev[k].fd == p[2 + nag + k].fd && (ev & (POLLIN | POLLHUP | POLLERR))) {
                if ((ev & (POLLHUP | POLLERR)) && !(ev & POLLIN))
                    dev_remove(k);
                else
                    dev_read(k);
            }
        }
        queue_run();
    }
    if (!test_out)
        ioctl(g_ui, UI_DEV_DESTROY);
    unlink(sock_path);
    return 0;
}
