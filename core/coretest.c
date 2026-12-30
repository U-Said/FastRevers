/* Runs the detector self-test from the command line: coretest  → report, exit code = failures.
 *
 * coretest --decide [exceptions.txt] reads lines "E<TAB>en<TAB>ru" or "R<TAB>en<TAB>ru" (UTF-8) from stdin,
 * where E/R is the layout the word was typed in, and prints 1 (switch) or 0 (keep) per line. F/U are the same for
 * the English / Ukrainian pair: F — typed in English, U — typed in Ukrainian (the third column is then Ukrainian);
 * G/H — English / Hebrew: G — typed in English, H — typed in Hebrew.
 * tools/extension/test-core.mjs uses it to check that the browser extension's JavaScript port decides the same. */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ls_core.h"
#include "fr_ui.h"

static int decide(const char *exc_path)
{
    if (exc_path) {
        FILE *f = fopen(exc_path, "rb");
        if (!f) {
            fprintf(stderr, "cannot open %s\n", exc_path);
            return 2;
        }
        static char data[1 << 20];
        size_t n = fread(data, 1, sizeof data, f);
        fclose(f);
        ls_exc_load(data, n);
    }
    static char line[8192];
    static ls_char en[1024], ru[1024];
    while (fgets(line, (int)sizeof line, stdin)) {
        size_t len = strlen(line);
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = 0;
        char *t1 = strchr(line, '\t');
        char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (!t1 || !t2 || !strchr("ERFUGH", line[0])) {
            puts("?");
            continue;
        }
        int en_len = ls_from_utf8(t1 + 1, (size_t)(t2 - t1 - 1), en, 1024);
        int ru_len = ls_from_utf8(t2 + 1, strlen(t2 + 1), ru, 1024);
        int uk = line[0] == 'F' || line[0] == 'U', he = line[0] == 'G' || line[0] == 'H';
        puts(ls_should_switch_lang(en, en_len, ru, ru_len, line[0] == 'E' || line[0] == 'F' || line[0] == 'G',
                                   he ? LS_LANG_HE : uk ? LS_LANG_UK : LS_LANG_RU)
                 ? "1"
                 : "0");
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "--decide") == 0)
        return decide(argc >= 3 ? argv[2] : NULL);
    static char report[16384];
    int fails = ls_selftest(report, (int)sizeof report);
    fputs(report, stdout);
    fails += fr_ui_selftest();
    printf("%d failed\n", fails);
    return fails;
}
