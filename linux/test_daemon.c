/* End-to-end test of fastreversd without a desktop:
 *   as root (CI):  fastreversd --socket /tmp/fr.sock &              then  test_daemon /tmp/fr.sock
 *   without root:  fastreversd --socket S --test-io IN OUT &        then  test_daemon S IN OUT   (IN, OUT: fifos)
 * The test is the session helper (answers which layout is active, switches it on request) and types on a virtual
 * test keyboard; it reads what the service types on its own virtual keyboard and compares. */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "proto.h"

static int kb = -1, out = -1, sock = -1, cur = 0, fails = 0;
static int remote;  /* keys come from the helper ("K code value"), as from a remote desktop program on X11 */
static char learned[256], layouts[128], options[32] = "T 1 1 0 1";

static void say(const char *s);
static void send_state(void)
{
    char y[160];
    snprintf(y, sizeof y, "Y %s", layouts);
    say(y);
    say(options);
    say("E");
    if (learned[0]) {
        char w[300];
        snprintf(w, sizeof w, "W %s", learned);
        say(w);
    }
}

static void set_layouts(const char *spec)
{
    snprintf(layouts, sizeof layouts, "%s", spec);
    send_state();
}
static int got[512], ngot;

static void sleep_ms(int ms)
{
    struct timespec t = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
}

static void say(const char *s)
{
    char line[512];
    int n = snprintf(line, sizeof line, "%s\n", s);
    if (write(sock, line, (size_t)n) != n) { perror("write"); exit(2); }
}

static char sbuf[8192];
static size_t slen;

/* Serve the service and collect what it types, until it is quiet for quiet_ms. */
static void pump(int quiet_ms)
{
    for (;;) {
        struct pollfd p[2] = {{sock, POLLIN, 0}, {out, POLLIN, 0}};
        if (poll(p, 2, quiet_ms) <= 0)
            return;
        if (p[0].revents & POLLIN) {
            ssize_t r = read(sock, sbuf + slen, sizeof sbuf - slen);
            if (r <= 0) { fprintf(stderr, "service closed the socket\n"); exit(2); }
            slen += (size_t)r;
            char *nl;
            while ((nl = memchr(sbuf, '\n', slen))) {
                *nl = 0;
                char line[1024];
                snprintf(line, sizeof line, "%s", sbuf);
                size_t used = (size_t)(nl - sbuf) + 1;
                memmove(sbuf, sbuf + used, slen - used);
                slen -= used;
                if (!strcmp(line, "R")) {
                    send_state();
                } else if (!strcmp(line, "Q")) {
                    char a[32];
                    snprintf(a, sizeof a, "C %d 0", cur);
                    say(a);
                } else if (line[0] == 'S') {
                    cur = atoi(line + 2);
                    say("OK");
                } else if (line[0] == 'L') {
                    snprintf(learned, sizeof learned, "%s", line + 2);
                }
            }
        }
        if (p[1].revents & POLLIN) {
            struct input_event ev[64];
            ssize_t r = read(out, ev, sizeof ev);
            for (int i = 0; i < (int)(r / (ssize_t)sizeof ev[0]); i++)
                if (ev[i].type == EV_KEY && ev[i].value == 1 && ngot < 512)
                    got[ngot++] = ev[i].code;
        }
    }
}

static void key(int code, int down)
{
    if (remote) {
        char l[32];
        snprintf(l, sizeof l, "K %d %d", code, down);
        say(l);
        pump(15);
        return;
    }
    struct input_event ev[2];
    memset(ev, 0, sizeof ev);
    ev[0].type = EV_KEY; ev[0].code = (unsigned short)code; ev[0].value = down;
    ev[1].type = EV_SYN; ev[1].code = SYN_REPORT;
    if (write(kb, ev, sizeof ev) != sizeof ev) { perror("kb"); exit(2); }
    pump(15);
}

static int code_of(char c)
{
    static const char *row = "qwertyuiop";
    static const char *row2 = "asdfghjkl";
    static const char *row3 = "zxcvbnm";
    const char *p;
    if ((p = strchr(row, c))) return KEY_Q + (int)(p - row);
    if ((p = strchr(row2, c))) return KEY_A + (int)(p - row2);
    if ((p = strchr(row3, c))) return KEY_Z + (int)(p - row3);
    switch (c) {
    case ' ': return KEY_SPACE; case ',': return KEY_COMMA; case '.': return KEY_DOT; case ';': return KEY_SEMICOLON;
    case '\'': return KEY_APOSTROPHE; case '[': return KEY_LEFTBRACE; case ']': return KEY_RIGHTBRACE; case '`': return KEY_GRAVE;
    case '/': return KEY_SLASH;
    }
    return 0;
}

/* Types the keys of s (an upper-case Latin letter is typed with Shift). */
static void type(const char *s)
{
    for (; *s; s++) {
        char c = *s;
        int shift = c >= 'A' && c <= 'Z';
        if (shift) { key(KEY_LEFTSHIFT, 1); c = (char)(c - 'A' + 'a'); }
        int k = code_of(c);
        key(k, 1);
        key(k, 0);
        if (shift) key(KEY_LEFTSHIFT, 0);
    }
}

/* The expected output: n Backspaces, then the keys of s ('^' before a letter: with Shift). */
static void expect(const char *name, int backspaces, const char *s, int layout)
{
    pump(400);
    int want[512], nw = 0;
    for (int i = 0; i < backspaces; i++) want[nw++] = KEY_BACKSPACE;
    for (; s && *s; s++) {
        if (*s == '^') { want[nw++] = KEY_LEFTSHIFT; continue; }
        want[nw++] = code_of(*s);
    }
    int ok = nw == ngot && !memcmp(want, got, (size_t)nw * sizeof(int)) && (layout < 0 || cur == layout);
    printf("%s %s (%d keys typed by the service, layout %d)\n", ok ? "ok  " : "FAIL", name, ngot, cur);
    if (!ok) {
        fails++;
        printf("     got:");
        for (int i = 0; i < ngot; i++) printf(" %d", got[i]);
        printf("\n    want:");
        for (int i = 0; i < nw; i++) printf(" %d", want[i]);
        printf("\n");
    }
    ngot = 0;
}

static int open_by_name(const char *name)
{
    for (int tries = 0; tries < 50; tries++) {
        DIR *d = opendir("/dev/input");
        struct dirent *e;
        while (d && (e = readdir(d))) {
            if (strncmp(e->d_name, "event", 5)) continue;
            char path[300], n[256] = "";
            snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
            int fd = open(path, O_RDONLY | O_NONBLOCK);
            if (fd < 0) continue;
            ioctl(fd, EVIOCGNAME(sizeof n), n);
            if (!strcmp(n, name)) { closedir(d); return fd; }
            close(fd);
        }
        if (d) closedir(d);
        sleep_ms(100);
    }
    return -1;
}

/* Several key events in one write: the service gets them all at once, as when typing very fast. */
static void burst(const int *codes, int n)
{
    struct input_event ev[64];
    memset(ev, 0, sizeof ev);
    int m = 0;
    for (int i = 0; i < n && m < 62; i++) {
        ev[m].type = EV_KEY; ev[m].code = (unsigned short)codes[i]; ev[m].value = 1; m++;
        ev[m].type = EV_KEY; ev[m].code = (unsigned short)codes[i]; ev[m].value = 0; m++;
    }
    if (write(kb, ev, (size_t)m * sizeof ev[0]) < 0) { perror("kb"); exit(2); }
    pump(15);
}

static void tap_shift(void)
{
    key(KEY_LEFTSHIFT, 1);
    key(KEY_LEFTSHIFT, 0);
}

int main(int argc, char **argv)
{
    if (argc != 2 && argc != 4) { fprintf(stderr, "usage: test_daemon SOCKET [IN OUT]\n"); return 2; }
    int pipes = argc == 4;
    if (pipes) {
        kb = open(argv[2], O_RDWR);
        out = open(argv[3], O_RDONLY | O_NONBLOCK);
        if (kb < 0 || out < 0) { perror("fifo"); return 2; }
    } else {
        kb = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
        if (kb < 0) { perror("/dev/uinput"); return 2; }
        ioctl(kb, UI_SET_EVBIT, EV_KEY);
        ioctl(kb, UI_SET_EVBIT, EV_SYN);
        for (int k = 1; k < 249; k++) ioctl(kb, UI_SET_KEYBIT, k);
        struct uinput_setup us;
        memset(&us, 0, sizeof us);
        us.id.bustype = BUS_VIRTUAL;
        snprintf(us.name, UINPUT_MAX_NAME_SIZE, "FastRevers test keyboard");
        if (ioctl(kb, UI_DEV_SETUP, &us) < 0 || ioctl(kb, UI_DEV_CREATE) < 0) { perror("uinput"); return 2; }
        out = open_by_name(FR_VIRTUAL_NAME);
        if (out < 0) { fprintf(stderr, "the service's virtual keyboard was not found\n"); return 2; }
        sleep_ms(500);  /* the service picks the new test keyboard up */
    }

    sock = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s", argv[1]);
    if (connect(sock, (struct sockaddr *)&sa, sizeof sa) < 0) { perror("connect"); return 2; }
    set_layouts("en:us:- ru:ru:-");
    pump(200);
    /* warm-up: the first key makes the service pick this helper and ask for its state ("R"); on a slow machine
     * that may take longer than one test, so an English word (left alone) goes first */
    cur = 0; type("hello "); pump(1500);
    ngot = 0;

    cur = 0; type("ghbdtn "); expect("ghbdtn -> привет", 7, "ghbdtn ", 1);
    type("hello "); expect("hello in Russian -> English", 6, "hello ", 0);
    type("hello "); expect("hello in English stays", 0, NULL, 0);
    cur = 0; type("Ghbdtn "); expect("Ghbdtn -> Привет (Shift kept)", 7, "^ghbdtn ", 1);
    cur = 0; type("ghbdtn "); expect("auto-fix before undo", 7, "ghbdtn ", 1);
    tap_shift(); tap_shift(); expect("double Shift undoes it", 7, "ghbdtn ", 0);
    printf("%s learned word: %s\n", !strcmp(learned, "ghbdtn") ? "ok  " : "FAIL", learned);
    if (strcmp(learned, "ghbdtn")) fails++;
    cur = 0; type("ghbdtn "); expect("a learned word is left alone", 0, NULL, 0);
    cur = 0; type("vbh"); tap_shift(); tap_shift(); expect("double Shift fixes by hand", 3, "vbh", 1);
    type(" ");
    cur = 0; type("rfr ltkf "); expect("two words", 4, "rfr ", 1);

    cur = 0;
    { static const int fast[] = {KEY_R, KEY_F, KEY_H, KEY_N, KEY_F, KEY_SPACE, KEY_J}; burst(fast, 7); }
    expect("typing on during the fix: the word is left alone", 0, NULL, 0);
    type(" ");
    ngot = 0;
    cur = 0; type("rfhnf "); expect("the same word typed at normal speed is fixed", 6, "rfhnf ", 1);

    cur = 0; type("HEllo "); expect("TWo capitals: HEllo -> Hello", 6, "^hello ", 0);
    snprintf(options, sizeof options, "T 1 1 1 1");
    say(options);
    pump(100);
    cur = 0; type("ckjdj "); expect("auto-fix before Backspace", 6, "ckjdj ", 1);
    key(KEY_BACKSPACE, 1); key(KEY_BACKSPACE, 0);
    expect("Backspace right after the fix brings the word back", 5, "ckjdj", 0);
    printf("%s learned word: %s\n", !strcmp(learned, "ckjdj") ? "ok  " : "FAIL", learned);
    if (strcmp(learned, "ckjdj")) fails++;
    type(" ");
    ngot = 0;

    set_layouts("en:us:- uk:ua:-");
    pump(200); ngot = 0;
    cur = 0; type("ghbdsn "); expect("Ukrainian: ghbdsn -> привіт", 7, "ghbdsn ", 1);

    set_layouts("en:us:- he:il:-");
    pump(200); ngot = 0;
    cur = 0; type("akuo "); expect("Hebrew: akuo -> שלום", 5, "akuo ", 1);
    cur = 1; type("hello "); expect("Hebrew: hello typed in Hebrew -> English", 6, "hello ", 0);

    set_layouts("en:us:- ru:ru:-");
    pump(200); ngot = 0;
    remote = 1;
    cur = 0; type("ghbdtn "); expect("remote desktop: ghbdtn -> привет", 7, "ghbdtn ", 1);
    cur = 0; type("vbh"); tap_shift(); tap_shift(); expect("remote desktop: double Shift fixes by hand", 3, "vbh", 1);
    key(KEY_ESC, 1); key(KEY_ESC, 0);
    cur = 0; type("vbh");
    for (int i = 0; i < 2; i++) { key(KEY_LEFTSHIFT, 1); sleep_ms(300); key(KEY_LEFTSHIFT, 0); sleep_ms(300); }
    expect("remote desktop: slow double Shift", 3, "vbh", 1);
    remote = 0;

    printf("%d failed\n", fails);
    if (!pipes)
        ioctl(kb, UI_DEV_DESTROY);
    return fails ? 1 : 0;
}
