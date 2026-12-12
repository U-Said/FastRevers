/* FastRevers — shared core. See ls_core.h.
 * There is no dictionary: a word is judged by Russian and English spelling rules
 * and by lists of frequent words. */
#include "ls_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXW 128

/* ------------------------------------------------------------------ UTF-8 */
int ls_from_utf8(const char *s, size_t len, ls_char *out, int cap)
{
    int n = 0;
    size_t i = 0;
    while (i < len && n < cap) {
        unsigned c = (unsigned char)s[i];
        uint32_t cp;
        int k;
        if (c < 0x80)                { cp = c;        k = 1; }
        else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; k = 2; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; k = 3; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; k = 4; }
        else { i++; continue; }
        if (i + (size_t)k > len)
            break;
        for (int j = 1; j < k; j++)
            cp = (cp << 6) | ((unsigned char)s[i + j] & 0x3F);
        i += (size_t)k;
        out[n++] = (ls_char)(cp > 0xFFFF ? 0xFFFD : cp);
    }
    return n;
}

int ls_to_utf8(const ls_char *s, int n, char *out, int cap)
{
    int k = 0;
    for (int i = 0; i < n; i++) {
        unsigned c = s[i];
        if (c < 0x80) {
            if (k + 1 > cap) break;
            out[k++] = (char)c;
        } else if (c < 0x800) {
            if (k + 2 > cap) break;
            out[k++] = (char)(0xC0 | (c >> 6));
            out[k++] = (char)(0x80 | (c & 0x3F));
        } else {
            if (k + 3 > cap) break;
            out[k++] = (char)(0xE0 | (c >> 12));
            out[k++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[k++] = (char)(0x80 | (c & 0x3F));
        }
    }
    return k;
}

/* ------------------------------------------------------------------ characters */
ls_char ls_lower(ls_char c)
{
    if (c >= 'A' && c <= 'Z') return (ls_char)(c + 32);
    if (c >= 0x410 && c <= 0x42F) return (ls_char)(c + 32);
    if (c >= 0x400 && c <= 0x40F) return (ls_char)(c + 80);
    if (c == 0x490) return 0x491; /* Ґ */
    return c;
}

static ls_char ls_upper(ls_char c)
{
    if (c >= 'a' && c <= 'z') return (ls_char)(c - 32);
    if (c >= 0x430 && c <= 0x44F) return (ls_char)(c - 32);
    if (c >= 0x450 && c <= 0x45F) return (ls_char)(c - 80);
    if (c == 0x491) return 0x490; /* ґ */
    return c;
}

void ls_lower_str(ls_char *s, int n)
{
    for (int i = 0; i < n; i++)
        s[i] = ls_lower(s[i]);
}

int ls_is_lat(ls_char c) { return c >= 'a' && c <= 'z'; }
int ls_is_cyr(ls_char c) { return (c >= 0x430 && c <= 0x44F) || c == 0x451; }
/* а-я without ъ ы э, plus є і ї ґ */
int ls_is_uk(ls_char c)
{
    return (c >= 0x430 && c <= 0x44F && c != 0x44A && c != 0x44B && c != 0x44D) || c == 0x454 || c == 0x456 ||
           c == 0x457 || c == 0x491;
}
int ls_is_he(ls_char c) { return c >= 0x5D0 && c <= 0x5EA; }
/* The Ukrainian apostrophe: ' (most layouts), ʼ (U+02BC), ’ (U+2019). */
static int is_apos(ls_char c) { return c == 0x27 || c == 0x2BC || c == 0x2019; }

int ls_latin_wins(const ls_char *s, int n)
{
    int lat = 0, cyr = 0;
    for (int i = 0; i < n; i++) {
        ls_char c = s[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))
            lat++;
        else if ((c >= 0x400 && c <= 0x45F) || c == 0x490 || c == 0x491 || (c >= 0x5D0 && c <= 0x5EA))
            cyr++;
    }
    return lat >= cyr;
}

void ls_map_text(ls_char *s, int n, const ls_char *from, const ls_char *to, int map_len)
{
    for (int i = 0; i < n; i++)
        for (int j = 0; j < map_len; j++)
            if (from[j] == s[i]) {
                s[i] = to[j];
                break;
            }
}

/* ------------------------------------------------------------------ word sets */
typedef struct { ls_char *s; int n; int used; } item;
typedef struct { item *tab; int cap, count; } wset;

static uint32_t hash_of(const ls_char *s, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= s[i];
        h *= 16777619u;
    }
    return h;
}

static int find_slot(const wset *w, const ls_char *s, int n)
{
    int mask = w->cap - 1;
    int i = (int)(hash_of(s, n) & (uint32_t)mask);
    while (w->tab[i].used) {
        if (w->tab[i].n == n && memcmp(w->tab[i].s, s, (size_t)n * sizeof(ls_char)) == 0)
            return i;
        i = (i + 1) & mask;
    }
    return i;
}

static void wset_grow(wset *w)
{
    int ocap = w->cap;
    item *old = w->tab;
    int ncap = ocap ? ocap * 2 : 64;
    item *tab = (item *)calloc((size_t)ncap, sizeof(item));
    if (!tab)
        return;
    w->tab = tab;
    w->cap = ncap;
    w->count = 0;
    for (int i = 0; i < ocap; i++)
        if (old[i].used) {
            w->tab[find_slot(w, old[i].s, old[i].n)] = old[i];
            w->count++;
        }
    free(old);
}

static int wset_has(const wset *w, const ls_char *s, int n)
{
    return w->cap && w->tab[find_slot(w, s, n)].used;
}

static void wset_add(wset *w, const ls_char *s, int n)
{
    if ((w->count + 1) * 2 > w->cap)
        wset_grow(w);
    if (!w->cap)
        return;
    int i = find_slot(w, s, n);
    if (w->tab[i].used)
        return;
    ls_char *copy = (ls_char *)malloc((size_t)(n ? n : 1) * sizeof(ls_char));
    if (!copy)
        return;
    if (n)
        memcpy(copy, s, (size_t)n * sizeof(ls_char));
    w->tab[i].s = copy;
    w->tab[i].n = n;
    w->tab[i].used = 1;
    w->count++;
}

static void wset_clear(wset *w)
{
    for (int i = 0; i < w->cap; i++)
        if (w->tab[i].used)
            free(w->tab[i].s);
    free(w->tab);
    w->tab = NULL;
    w->cap = w->count = 0;
}

/* Space-separated UTF-8 words; the empty word is added too (it matters for onsets/codas). */
static void wset_add_words(wset *w, const char *words)
{
    ls_char tmp[MAXW];
    wset_add(w, tmp, 0);
    const char *p = words;
    while (*p) {
        while (*p == ' ')
            p++;
        const char *q = p;
        while (*q && *q != ' ')
            q++;
        if (q > p)
            wset_add(w, tmp, ls_from_utf8(p, (size_t)(q - p), tmp, MAXW));
        p = q;
    }
}

/* ------------------------------------------------------------------ word lists */
/* Lists of frequent words were compiled for this project (with an AI assistant) and are not copied from
   third-party dictionaries; MIT, like the rest of the code. */
static const char COMMON_EN[] =
    "the be to of and in that have it for not on with he as you do at this but his by from they we say her she or an "
    "will my one all would there their what so up out if about who get which go me when make can like time no just him "
    "know take people into year your good some could them see other than then now look only come its over think also "
    "back after use two how our work first well way even new want because any these give day most us is are was were "
    "been has had did am being here very much more many such those own same too where why while should must may might "
    "each every both few again once before between under through during without against around off down still never "
    "always often really maybe yes ok okay hello hi hey thanks thank please sorry love help need find tell ask try call "
    "keep let put seem feel become leave mean name home world life hand part place case week number point fact group "
    "problem thing man woman child school state family house company system program question money right left long "
    "little big great small old high low next last best better sure true false null file code data test user login "
    "email password google windows linux python java script http https ftp www html css xml json sql php pdf txt jpg "
    "jpeg png gif svg exe dll zip rar mp3 mp4 usb cpu gpu ram ssd hdd wifi api url uri sdk ide git npm pip src cmd ssh "
    "vpn dns tcp udp ip id ui ux qa pr vs tv pc db js ts cs py md rb kb mb gb px pt hr br td tr th ul ol li div img "
    "btn std str int ptr len num max min avg tmp msg cfg app dev prod docs lib bin etc usr var opt i.e e.g fly sky dry "
    "cry shy spy fry myth sync lynx hymn crypt gym printf sprintf fprintf scanf kubectl href rgba rgb stdin stdout "
    "stderr nginx mkdir chmod chown sudo grep curl wget argv argc args kwargs utf ascii uuid guid tsx jsx yml yaml "
    "toml csv tsv sqlite mysql redis nodejs webpack eslint pytest numpy scipy github gitlab vscode powershell dotnet "
    "nuget xcode docker async await const struct enum void bool char float double string array object class public "
    "private static return import export function default brew zsh bash macos";

static const char COMMON_RU[] =
    "и в не на я что он с как а то по это она этот к но они мы все всё у же вы за бы так от его её ее из ты да нет "
    "для о мне меня был была было были быть есть ещё еще уже или если когда только вот тоже себя свой мой твой наш "
    "ваш их там тут здесь где кто чем чтобы до ли ну под при над без про через после очень можно надо нужно будет "
    "буду будем раз два три год день время дело жизнь рука человек люди слово место лицо друг дом сам сама само "
    "самый который которая которые этого этом эта эти тот та те того тем том них него неё нее ним ней нас нам вас "
    "вам тебя тебе себе мной тобой один одна одно ничего никогда всегда сейчас теперь потом тогда потому почему "
    "зачем куда откуда сколько какой какая какие такой такая такие другой другие новый большой хорошо плохо "
    "спасибо пожалуйста привет пока ладно давай может могу можешь хочу хочешь знаю знаешь думаю говорит сказал "
    "сказала сделать делать работа работать вопрос ответ более менее много мало также либо ведь даже лишь уж "
    "вдруг почти совсем просто конечно наверное кстати например значит вообще именно сегодня завтра вчера утро "
    "вечер ночь ща шт ша ок здравствуйте добрый доброе понял поняла ясно точно типа короче блин норм нормально "
    "дела чё че щас";

static const char ONSETS[] =
    "b bl br c ch chr cl cr d dr dw f fl fr g gh gl gn gr h j k kl kn kr l m n p ph phr pl pr ps q r rh s sc sch scr "
    "sh shr sk sl sm sn sp sph spl spr st str sv sw t th thr tr ts tw v w wh wr x z";

static const char CODAS[] =
    "b bb bs bt bts c ch ck cks cs ct cts d dd dds ds dth dz f ff ffs fs ft fth fths fts g gg gs gh ghs ght ghts gm gn "
    "gns h hm hn hs k ks l lb lbs lc lch ld lds lf lfs lfth lk lks ll lls lm lms ln lp lps lpt ls lt lth lts ltz lv m "
    "mb mbs mm mn mns mp mps mpt mpts ms mth n nc nch nct ncts nd nds ng ngs ngst ngth ngths nk nks nn ns nst nt nth "
    "nths nts ntz nx nz p pp ps pt pth pths pts r rb rbs rc rch rd rds rf rfs rg rgs rk rks rl rld rlds rls rm rms "
    "rmth rn rns rp rps rpt rr rs rsh rst rsts rt rth rths rts rtz rv rz s sc sh sk sks sm sms sp sps ss st sts t tch "
    "th thm thms ths ts tt tts tz v vs w wd wds wk wks wl wls wn wns ws wt wth x xt xth xts z zz";

static const char BAD_EN[] =
    "vb vc vd vf vg vh vj vk vm vp vq vt vw vx vz zx xz qq wx wq wj hx hj hq kx kq kz kj pq pz cx cj cv cf cg cp cw "
    "bx bq dx dq fq fx fz fv gq gx mq mx mz mj lx lq tq tx sx zc zd zf zg zj zk zp zq zr zs zv zw xj xk xg";

static const char COMMON_UK[] =
    "і й та що це як але він вона воно ми ви вони я ти так ні не на в у з із зі до від для про по за під над між "
    "через без після при цей ця ці той ті тут там де коли якщо щоб бо або чи ще вже теж також лише тільки дуже "
    "можна треба потрібно буде буду будемо був була було були бути є мене мені тебе тобі його її їх їм нам вам нас "
    "вас себе свій своя своє свої мій моя моє мої твій твоя твоє наш наша наше ваш ваша хто чому навіщо куди звідки "
    "скільки який яка яке які такий така таке такі інший інша інше інші новий нова великий добре погано дякую будь "
    "ласка привіт бувай гаразд давай може можу можеш хочу хочеш знаю знаєш думаю каже сказав сказала зробити "
    "робити робота працювати питання відповідь більше менше багато мало навіть просто звичайно мабуть речі "
    "наприклад отже взагалі саме сьогодні завтра вчора ранок вечір ніч день рік час життя людина люди слово місце "
    "друг дім сам сама само один одна одне нічого ніколи завжди зараз тепер потім тоді тому ось все всі усе усі "
    "весь вся добрий доброго дня вечора ранку вітаю зрозумів зрозуміла ясно точно звісно окей ок шо ну ага угу "
    "україна україни києва київ гривня гривні";

/* Hebrew: frequent words, plus short real words that the keys of common English words give in the Hebrew layout
   (as→שד, so→דם, her→יקר…): typed in Hebrew on purpose, they are never "fixed" to English. */
static const char COMMON_HE[] =
    "של את לא על זה אני הוא היא אתה אתם אנחנו הם הן יש אין כן גם אבל או כי אם מה מי איך למה איפה מתי כל עם בין "
    "אחרי לפני עוד רק כבר אז פה שם היום מחר אתמול טוב רע תודה בבקשה שלום סליחה בסדר יפה מאוד הרבה קצת עכשיו "
    "אחד אחת שני שתי שלוש ארבע חמש הזה הזאת האלה אותו אותה אותי לי לך לו לה לנו לכם להם שלי שלך שלו שלה שלנו "
    "שלכם שלהם בית ילד ילדה איש אישה יום שנה זמן דבר עבודה מים אוכל רוצה רוצים יודע יודעת חושב אומר אמר אמרה "
    "עושה לעשות ללכת לבוא בוא אפשר צריך צריכה יכול יכולה נכון באמת ממש סתם אולי בטח ביי היי אחי ישראל עברית "
    "ספר כתב שבת חג בוקר ערב לילה כמה הכל משהו מישהו שום כלום תמיד אף פעם שבוע חודש חבר חדר כסף שקל דקה מקום "
    "דרך לחם חלב שוק טלפון מסך משתמש חשבון קטן חדש זול קשה קל חשוב שמח לכתוב לקרוא שוב לבד סרט אדום לבן שחור "
    "עץ כלב חתול רופא מורה עובד תחת בתוך מול בגלל תל תה עוף קניות קובץ מקלדת סבבה יאללה מייל ללמוד לשחק לקנות "
    "לתת עשיתי חושבת עושים צהריים פתרון עיתון קורה מזל ברוך "
    "דם שד יקר שמט דובי השר דאג פאר פר הד אה חד אד בד פס נר אי צג בישר שפן דגל בדה בדד מם שא דיק";

/* English words that are never turned into Hebrew: their keys give a common Hebrew word (cut→בוא, re→רק,
   ha→יש, vi→הן), or they are chat abbreviations that look like Hebrew in the Hebrew layout. */
static const char EN_KEEP_HE[] =
    "cut re ha vi smh thx gtg fyi ttyl lmk hbu wyd ikr pkg ctx env cmake graph paragraph bargraph thaw spry dreamt "
    "gtest mkv mpv crt dst chk gms tsx venv kwarg hwnd sizeof typeof nullptr jvm npx pnpm vcpkg pcre gpg pthread "
    "gvfs atanh tanh apk xapk snapd zstd dbus gtk gpl chr erfc djpeg cjpeg ktx fsctl smb smbj smbfs";

static wset g_common_en, g_common_ru, g_onsets, g_codas, g_bad_en, g_common_uk, g_common_he, g_en_keep_he;
static wset g_exc, g_apps;
static int g_inited;

/* Short Russian letter sets, decoded once. */
enum { S_RUV, S_SOFT_HARD_Y, S_AFTER_HARD, S_AFTER_SOFT, S_BEFORE_Y, S_AFTER_J,
       S_BEFORE_SHCH, S_AFTER_SHCH, S_AFTER_CH, S_AFTER_ZH, S_AFTER_SH, S_AFTER_TS, S_AFTER_F,
       S_COUNT };
static const char *const SET_SRC[S_COUNT] = {
    "аеёиоуыэюя",      /* S_RUV */
    "ъьы",             /* S_SOFT_HARD_Y: cannot start a word */
    "еёюя",            /* S_AFTER_HARD: what may follow ъ */
    "ыйау",            /* S_AFTER_SOFT: what may not follow ь */
    "жшчщйгкх",        /* S_BEFORE_Y: what may not precede ы */
    "йёэ",             /* S_AFTER_J */
    "гджзклпсфхцчшщ",  /* S_BEFORE_SHCH */
    "аеёиоун",         /* S_AFTER_SHCH: the only letters after щ */
    "бгджзпфхцсяю",    /* S_AFTER_CH */
    "фхцчшптзя",       /* S_AFTER_ZH */
    "жзчцфхбгдя",      /* S_AFTER_SH */
    "бгджзпфхчшяюё",   /* S_AFTER_TS */
    "бвгджзпхц",       /* S_AFTER_F */
};
static ls_char g_sets[S_COUNT][16];

/* Short Ukrainian letter sets. */
enum { U_V, U_SOFT_OK, U_AFTER_APOS, U_AFTER_J, U_BEFORE_SHCH, U_AFTER_SHCH, U_AFTER_CH, U_AFTER_ZH, U_AFTER_SH,
       U_AFTER_TS, U_AFTER_F, U_COUNT };
static const char *const UK_SET_SRC[U_COUNT] = {
    "аеиіоуюяєї",      /* U_V */
    "дтзсцлнр",        /* U_SOFT_OK: the only letters ь may follow */
    "яюєї",            /* U_AFTER_APOS: the only letters after the apostrophe */
    "йїєьіия",         /* U_AFTER_J: what may not follow й */
    "гґджзклпсфхцчшщ", /* U_BEFORE_SHCH: what may not precede щ */
    "аеиіоуюяєїн",     /* U_AFTER_SHCH: the only letters after щ */
    "бгґджзпфхцсяюєї", /* U_AFTER_CH */
    "фхцчшптзяюєї",    /* U_AFTER_ZH */
    "жзчцфхбгґдяюєї",  /* U_AFTER_SH */
    "бгґджзпфхчшїє",   /* U_AFTER_TS (ця, цю are fine) */
    "бвгґджзпхц",      /* U_AFTER_F */
};
static ls_char g_uk_sets[U_COUNT][16];

static int in_uk(int set, ls_char c)
{
    for (const ls_char *p = g_uk_sets[set]; *p; p++)
        if (*p == c)
            return 1;
    return 0;
}

static int in_set(int set, ls_char c)
{
    for (const ls_char *p = g_sets[set]; *p; p++)
        if (*p == c)
            return 1;
    return 0;
}

static void ls_init(void)
{
    if (g_inited)
        return;
    g_inited = 1;
    wset_add_words(&g_common_en, COMMON_EN);
    wset_add_words(&g_common_ru, COMMON_RU);
    wset_add_words(&g_common_uk, COMMON_UK);
    wset_add_words(&g_common_he, COMMON_HE);
    wset_add_words(&g_en_keep_he, EN_KEEP_HE);
    wset_add_words(&g_onsets, ONSETS);
    wset_add_words(&g_codas, CODAS);
    wset_add_words(&g_bad_en, BAD_EN);
    for (int i = 0; i < S_COUNT; i++) {
        int n = ls_from_utf8(SET_SRC[i], strlen(SET_SRC[i]), g_sets[i], 15);
        g_sets[i][n] = 0;
    }
    for (int i = 0; i < U_COUNT; i++) {
        int n = ls_from_utf8(UK_SET_SRC[i], strlen(UK_SET_SRC[i]), g_uk_sets[i], 15);
        g_uk_sets[i][n] = 0;
    }
}

/* ------------------------------------------------------------------ Russian rules */
#define CH(x) ((ls_char)(x))
static const ls_char RU_SOFT = 0x44C, RU_HARD = 0x44A, RU_Y = 0x44B, RU_J = 0x439, RU_JO = 0x451,
                     RU_SHCH = 0x449, RU_CH = 0x447, RU_ZH = 0x436, RU_SH = 0x448, RU_TS = 0x446,
                     RU_F = 0x444, RU_E = 0x44D;

/* p — previous letter, c — current one: true when the pair does not occur in Russian. */
static int bad_ru(ls_char p, ls_char c)
{
    int pv = in_set(S_RUV, p);
    if (c == RU_SOFT || c == RU_HARD)
        return pv || p == RU_J || p == RU_SOFT || p == RU_HARD || p == CH('-');
    if (p == CH('-')) return 0;
    if (p == RU_HARD) return !in_set(S_AFTER_HARD, c);
    if (p == RU_SOFT) return in_set(S_AFTER_SOFT, c);
    if (c == RU_Y)    return pv || in_set(S_BEFORE_Y, p);
    if (p == RU_JO)   return in_set(S_RUV, c);
    if (p == RU_J)    return in_set(S_AFTER_J, c);
    if (c == RU_SHCH) return in_set(S_BEFORE_SHCH, p);
    if (p == RU_SHCH) return !in_set(S_AFTER_SHCH, c);
    if (p == RU_CH)   return in_set(S_AFTER_CH, c);
    if (p == RU_ZH)   return in_set(S_AFTER_ZH, c);
    if (p == RU_SH)   return in_set(S_AFTER_SH, c);
    if (p == RU_TS)   return in_set(S_AFTER_TS, c);
    if (p == RU_F)    return in_set(S_AFTER_F, c);
    if (p == RU_E)    return c == RU_E;
    return 0;
}

static int ru_plausible(const ls_char *w, int n)
{
    if (n < 3)
        return 0;
    if (in_set(S_SOFT_HARD_Y, w[0]) || w[n - 1] == RU_HARD)
        return 0;
    int has_v = 0, run = 0;
    ls_char p = 0, pp = 0;
    for (int i = 0; i < n; i++) {
        ls_char c = w[i];
        if (c == CH('-')) {
            if (i == 0 || i == n - 1)
                return 0;
            run = 0;
        } else {
            if (!ls_is_cyr(c))
                return 0;
            if (in_set(S_RUV, c)) {
                has_v = 1;
                run = 0;
            } else if (c != RU_SOFT && c != RU_HARD) {
                if (++run > 5)
                    return 0;
            }
            if (i > 0) {
                if (bad_ru(p, c))
                    return 0;
                if (i > 1 && p == c && pp == c)
                    return 0;
            }
        }
        pp = p;
        p = c;
    }
    return has_v;
}

/* ------------------------------------------------------------------ Ukrainian rules */
static const ls_char UK_SOFT = 0x44C, UK_J = 0x439, UK_JI = 0x457, UK_JE = 0x454, UK_O = 0x43E;

/* p — previous character, c — current one (a letter or the apostrophe): true when the pair does not occur. */
static int bad_uk(ls_char p, ls_char c)
{
    int pv = in_uk(U_V, p);
    if (c == UK_SOFT)
        return !in_uk(U_SOFT_OK, p);
    if (is_apos(c))
        return pv || p == UK_SOFT || p == UK_J || is_apos(p) || p == CH('-');
    if (p == CH('-')) return 0;
    if (is_apos(p))   return !in_uk(U_AFTER_APOS, c);
    if (c == UK_JI)   return !pv;
    if (p == UK_SOFT) return (in_uk(U_V, c) && c != UK_O) || c == UK_J;
    if (p == UK_J)    return in_uk(U_AFTER_J, c);
    if (c == RU_SHCH) return in_uk(U_BEFORE_SHCH, p);
    if (p == RU_SHCH) return !in_uk(U_AFTER_SHCH, c);
    if (p == RU_CH)   return in_uk(U_AFTER_CH, c);
    if (p == RU_ZH)   return in_uk(U_AFTER_ZH, c);
    if (p == RU_SH)   return in_uk(U_AFTER_SH, c);
    if (p == RU_TS)   return in_uk(U_AFTER_TS, c);
    if (p == RU_F)    return in_uk(U_AFTER_F, c);
    return 0;
}

static int uk_plausible(const ls_char *w, int n)
{
    if (n < 3)
        return 0;
    if (w[0] == UK_SOFT || is_apos(w[0]) || is_apos(w[n - 1]))
        return 0;
    int has_v = 0, run = 0;
    ls_char p = 0, pp = 0;
    for (int i = 0; i < n; i++) {
        ls_char c = w[i];
        if (c == CH('-')) {
            if (i == 0 || i == n - 1)
                return 0;
            run = 0;
        } else {
            if (!ls_is_uk(c) && !is_apos(c))
                return 0;
            if (in_uk(U_V, c)) {
                has_v = 1;
                run = 0;
            } else if (c != UK_SOFT && !is_apos(c)) {
                if (++run > 5)
                    return 0;
            }
            if (i > 0) {
                if (bad_uk(p, c))
                    return 0;
                if (i > 1 && p == c && pp == c)
                    return 0;
                /* є after a consonant only ends a word: синє, третє */
                if (c == UK_JE && i < n - 1 && !in_uk(U_V, p) && !is_apos(p) && p != CH('-'))
                    return 0;
            }
        }
        pp = p;
        p = c;
    }
    return has_v;
}

/* ------------------------------------------------------------------ Hebrew rules */
/* No vowels are written, so the rules are about letter forms: the final forms ך ם ן ף ץ stand only at the end of
   a word, and כ מ נ פ צ never do. That alone rules out most English words typed in the Hebrew layout (i o l ; .
   give final forms, f n p m b give the others). */
static int he_final(ls_char c) { return c == 0x5DA || c == 0x5DD || c == 0x5DF || c == 0x5E3 || c == 0x5E5; }
static int he_nonfinal(ls_char c) { return c == 0x5DB || c == 0x5DE || c == 0x5E0 || c == 0x5E4 || c == 0x5E6; }
static int he_mater(ls_char c) { return c == 0x5D0 || c == 0x5D4 || c == 0x5D5 || c == 0x5D9 || c == 0x5E2; } /* אהויע */
static int he_geresh_ok(ls_char c) { return c == 0x5D2 || c == 0x5D6 || c == 0x5E6 || c == 0x5E5 || c == 0x5EA; } /* ג ז צ ץ ת */
static int is_geresh(ls_char c) { return c == 0x27 || c == 0x5F3 || c == 0x2019; }

/* A possible Hebrew spelling: letter forms, geresh and gershayim in their places. */
static int he_valid(const ls_char *w, int n)
{
    int letters = 0;
    for (int i = 0; i < n; i++) {
        ls_char c = w[i];
        if (is_geresh(c)) {  /* ג' ז' צ' ת' */
            if (i == 0 || !he_geresh_ok(w[i - 1]))
                return 0;
            continue;
        }
        if (c == CH('"') || c == 0x5F4) {  /* gershayim before the last letter: צה"ל */
            if (i == 0 || i != n - 2)
                return 0;
            continue;
        }
        if (!ls_is_he(c))
            return 0;
        letters++;
        if (i > 1 && c == w[i - 1] && c == w[i - 2])
            return 0;
        int at_end = i == n - 1 || (i == n - 2 && is_geresh(w[n - 1]));
        if (he_final(c) && !at_end)
            return 0;
        if (i == n - 1 && he_nonfinal(c))
            return 0;
    }
    return letters > 0;
}

/* Hebrew is written without vowels, so a valid spelling says little; to fix an English-layout word into Hebrew
   it must also look like a word: three letters with one of א ה ו י ע, or more letters, no doubled letter
   (apps, attr, ffmpeg typed in English would otherwise pass), at most five letters in a row without א ה ו י ע. */
static int he_plausible(const ls_char *w, int n)
{
    if (!he_valid(w, n))
        return 0;
    int letters = 0, mater = 0, run = 0;
    for (int i = 0; i < n; i++) {
        ls_char c = w[i];
        if (!ls_is_he(c))
            continue;
        letters++;
        if (i > 0 && c == w[i - 1])
            return 0;
        if (he_mater(c)) {
            mater = 1;
            run = 0;
        } else if (++run > 5) {
            return 0;
        }
    }
    return letters > 3 || (letters == 3 && mater);
}

/* ------------------------------------------------------------------ English rules */
static int is_en_vowel(ls_char c)
{
    return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y';
}

static int en_plausible_word(const ls_char *w, int n)
{
    if (n <= 0)
        return 0;
    int first = -1, last = -1, run = 0, strong = 0;
    for (int i = 0; i < n; i++) {
        ls_char c = w[i];
        if (!ls_is_lat(c))
            return 0;
        if (is_en_vowel(c)) {
            if (first < 0)
                first = i;
            last = i;
            run = 0;
            if (c != 'y')
                strong = 1;
        } else if (++run > 5) {
            return 0;
        }
        if (i < n - 1) {
            ls_char d = w[i + 1];
            if (c == 'q' && d != 'u')
                return 0;
            if (c == 'j' && !is_en_vowel(d))
                return 0;
            if (wset_has(&g_bad_en, w + i, 2))
                return 0;
        } else if (c == 'q' || c == 'j') {
            return 0;
        }
    }
    if (!strong)
        return 0;
    return wset_has(&g_onsets, w, first) && wset_has(&g_codas, w + last + 1, n - last - 1);
}

/* A token like "file.txt" or "don't": split on non-letters. */
static int en_plausible_token(const ls_char *t, int n)
{
    int any = 0, start = -1;
    for (int i = 0; i <= n; i++) {
        if (i < n && ls_is_lat(t[i])) {
            if (start < 0)
                start = i;
            continue;
        }
        if (start < 0)
            continue;
        int len = i - start;
        if (en_plausible_word(t + start, len)) {
            if (len >= 2)
                any = 1;
        } else if (len > 3) {
            return 0;
        }
        start = -1;
    }
    return any;
}

/* cyr: 0 — latin letters, 1 — Russian, 2 — Ukrainian, 3 — Hebrew */
static int letter_of(ls_char c, int cyr)
{
    return cyr == 3 ? ls_is_he(c) : cyr == 2 ? ls_is_uk(c) : cyr ? ls_is_cyr(c) : ls_is_lat(c);
}

static void trim_to(const ls_char *s, int n, int cyr, int *from, int *len)
{
    int a = 0, b = n - 1;
    while (a <= b && !letter_of(s[a], cyr))
        a++;
    while (b >= a && !letter_of(s[b], cyr))
        b--;
    *from = a;
    *len = b - a + 1;
}

static int all_lat(const ls_char *s, int n)
{
    if (n <= 0)
        return 0;
    for (int i = 0; i < n; i++)
        if (!ls_is_lat(s[i]))
            return 0;
    return 1;
}

/* ------------------------------------------------------------------ the decision */
int ls_should_switch(const ls_char *en_in, int en_len, const ls_char *ru_in, int ru_len, int cur_is_en)
{
    return ls_should_switch_lang(en_in, en_len, ru_in, ru_len, cur_is_en, LS_LANG_RU);
}

/* ru* below is the other language's text (Russian or Ukrainian). */
int ls_should_switch_lang(const ls_char *en_in, int en_len, const ls_char *ru_in, int ru_len, int cur_is_en, int lang)
{
    ls_init();
    const int uk = lang == LS_LANG_UK, he = lang == LS_LANG_HE;
    const wset *common_xx = he ? &g_common_he : uk ? &g_common_uk : &g_common_ru;
    int (*plausible)(const ls_char *, int) = he ? he_plausible : uk ? uk_plausible : ru_plausible;
    if (en_len <= 0 || ru_len <= 0 || en_len > MAXW || ru_len > MAXW)
        return 0;
    const ls_char *cur = cur_is_en ? en_in : ru_in;
    int cur_len = cur_is_en ? en_len : ru_len;
    int letters = 0, has_lower = 0;
    for (int i = 0; i < cur_len; i++) {
        ls_char c = cur[i];
        if (c >= '0' && c <= '9')
            return 0;
        if (ls_upper(c) != ls_lower(c)) {
            letters++;
            if (c != ls_upper(c))
                has_lower = 1;
        }
    }
    if (letters >= 2 && !has_lower)            /* ABBREVIATIONS are left alone */
        return 0;

    ls_char en[MAXW], ru[MAXW];
    memcpy(en, en_in, (size_t)en_len * sizeof(ls_char));
    memcpy(ru, ru_in, (size_t)ru_len * sizeof(ls_char));
    ls_lower_str(en, en_len);
    ls_lower_str(ru, ru_len);
    if (cur_is_en ? wset_has(&g_exc, en, en_len) : wset_has(&g_exc, ru, ru_len))
        return 0;

    int ef, el, rf, rl;
    trim_to(en, en_len, 0, &ef, &el);
    trim_to(ru, ru_len, he ? 3 : uk ? 2 : 1, &rf, &rl);
    const ls_char *ec = en + ef, *rc = ru + rf;

    if (cur_is_en) {
        if (rl < 2)
            return 0;
        if (he) {
            for (int i = 0; i < ru_len; i++)  /* Shift in the Hebrew layout gives Latin capitals: leave such words */
                if (ls_is_lat(ru[i]))
                    return 0;
            if (wset_has(&g_en_keep_he, ec, el))
                return 0;
            if (el > 2 && ec[el - 1] == 's' &&
                (wset_has(&g_common_en, ec, el - 1) || wset_has(&g_en_keep_he, ec, el - 1)))  /* apps, graphs */
                return 0;
        }
        if (wset_has(&g_exc, ec, el) || wset_has(&g_common_en, ec, el))
            return 0;
        if (wset_has(common_xx, rc, rl))
            return 1;
        return plausible(rc, rl) && !en_plausible_token(ec, el);
    }
    if (el < 2 || !all_lat(ec, el))
        return 0;
    if (wset_has(&g_exc, rc, rl) || wset_has(common_xx, rc, rl))
        return 0;
    if (he) {
        /* ת ץ ף are on the , . ; keys: when the English side lost them as punctuation ("tr." from ארץ), the word
           is fixed only if it cannot be Hebrew. */
        if (wset_has(&g_common_en, ec, el))
            return el == en_len ? 1 : !he_valid(rc, rl);
        return el >= 3 && !he_valid(rc, rl) && en_plausible_word(ec, el);
    }
    if (wset_has(&g_common_en, ec, el))
        return 1;
    return el >= 3 && !plausible(rc, rl) && en_plausible_word(ec, el);
}

/* ------------------------------------------------------------------ exceptions */
void ls_exc_reset(void)
{
    wset_clear(&g_exc);
    wset_clear(&g_apps);
}

void ls_exc_add_word(const ls_char *w, int n)
{
    ls_char tmp[MAXW];
    if (n <= 0 || n > MAXW)
        return;
    memcpy(tmp, w, (size_t)n * sizeof(ls_char));
    ls_lower_str(tmp, n);
    wset_add(&g_exc, tmp, n);
}

int ls_exc_has_word(const ls_char *w, int n)
{
    ls_char tmp[MAXW];
    if (n <= 0 || n > MAXW)
        return 0;
    memcpy(tmp, w, (size_t)n * sizeof(ls_char));
    ls_lower_str(tmp, n);
    return wset_has(&g_exc, tmp, n);
}

void ls_app_add_utf8(const char *name)
{
    ls_char tmp[MAXW];
    int n = ls_from_utf8(name, strlen(name), tmp, MAXW);
    ls_lower_str(tmp, n);
    if (n > 0)
        wset_add(&g_apps, tmp, n);
}

int ls_app_excluded(const ls_char *name, int n)
{
    ls_char tmp[MAXW];
    if (n <= 0 || n > MAXW)
        return 0;
    memcpy(tmp, name, (size_t)n * sizeof(ls_char));
    ls_lower_str(tmp, n);
    return wset_has(&g_apps, tmp, n);
}

void ls_exc_load(const char *data, size_t len)
{
    size_t i = 0;
    if (len >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF)
        i = 3;
    while (i < len) {
        size_t e = i;
        while (e < len && data[e] != '\n')
            e++;
        size_t a = i, b = e;
        while (a < b && (data[a] == ' ' || data[a] == '\t' || data[a] == '\r'))
            a++;
        while (b > a && (data[b - 1] == ' ' || data[b - 1] == '\t' || data[b - 1] == '\r'))
            b--;
        if (b > a && data[a] != '#') {
            ls_char w[MAXW];
            if (data[a] == '@') {
                int n = ls_from_utf8(data + a + 1, b - a - 1, w, MAXW);
                ls_lower_str(w, n);
                if (n > 0)
                    wset_add(&g_apps, w, n);
            } else {
                int n = ls_from_utf8(data + a, b - a, w, MAXW);
                ls_exc_add_word(w, n);
            }
        }
        i = e + 1;
    }
}

/* ------------------------------------------------------------------ self-test */
/* The standard US and Russian (ЙЦУКЕН) layouts, key by key. */
static const char TAB_EN[] =
    "`qwertyuiop[]asdfghjkl;'zxcvbnm,./~QWERTYUIOP{}ASDFGHJKL:\"ZXCVBNM<>?@#$^&|";
static const char TAB_RU[] =
    "ёйцукенгшщзхъфывапролджэячсмитьбю.ЁЙЦУКЕНГШЩЗХЪФЫВАПРОЛДЖЭЯЧСМИТЬБЮ,\"№;:?/";

/* The standard Hebrew layout (SI-1452), unshifted keys; Shift gives the Latin capitals, as in TAB_EN. */
static const char TAB_HE[] =
    ";/'קראטוןםפ][שדגכעיחלךף,זסבהנמצתץ.~QWERTYUIOP{}ASDFGHJKL:\"ZXCVBNM<>?@#$^&|";

/* The standard Ukrainian layout: і ї є in place of ы ъ э, the apostrophe on the ё key. */
static const char TAB_UK[] =
    "'йцукенгшщзхїфівапролджєячсмитьбю.ʼЙЦУКЕНГШЩЗХЇФІВАПРОЛДЖЄЯЧСМИТЬБЮ,\"№;:?/";

typedef struct { const char *typed; int cur_is_en; int expect; } tcase;
static const tcase CASES[] = {
    /* typed in the English layout */
    {"ghbdtn", 1, 1}, {"Ghbdtn", 1, 1}, {"rfr", 1, 1}, {"xnj", 1, 1}, {"relf", 1, 1}, {"ytn", 1, 1},
    {"k.,jdm", 1, 1}, {"cgfcb,j", 1, 1}, {"vjcrdf", 1, 1}, {"[jhjij", 1, 1}, {"e;t", 1, 1}, {"ghbdtn?", 1, 1},
    {"hello", 1, 0}, {"the", 1, 0}, {"printf", 1, 0}, {"file.txt", 1, 0}, {"google.com", 1, 0}, {"pdf", 1, 0},
    {"grep", 1, 0}, {"world", 1, 0}, {"don't", 1, 0}, {"HTTP", 1, 0}, {"GHBDTN", 1, 0}, {"abc123", 1, 0},
    {"kubectl", 1, 0}, {"strength", 1, 0},
    /* typed in the Russian layout */
    {"руддщ", 0, 1}, {"цщкдв", 0, 1}, {"еру", 0, 1}, {"ершы", 0, 1}, {"сщьзгеук", 0, 1}, {"цштвщц", 0, 1},
    {"привет", 0, 0}, {"днк", 0, 0}, {"хорошо", 0, 0}, {"компьютер", 0, 0}, {"спс", 0, 0}, {"молоко", 0, 0},
};

/* Ukrainian: typed word, layout, expected decision. */
static const tcase UK_CASES[] = {
    {"ghbdsn", 1, 1}, {"lzre.", 1, 1}, {"lj,ht", 1, 1}, {"nfr", 1, 1}, {"v`zcj", 1, 1}, {"cmjujlys", 1, 1},
    {"rhf]yf", 1, 1}, {"hello", 1, 0}, {"this", 1, 0}, {"file.txt", 1, 0}, {"don't", 1, 0}, {"strength", 1, 0},
    {"руддщ", 0, 1}, {"цщкдв", 0, 1}, {"ерші", 0, 1}, {"привіт", 0, 0}, {"дякую", 0, 0},
    {"м'ясо", 0, 0}, {"їжак", 0, 0}, {"сьогодні", 0, 0}, {"добре", 0, 0}, {"країна", 0, 0}, {"синє", 0, 0},
    {"щоб", 0, 0}, {"з'їзд", 0, 0},
};

/* Hebrew: typed word, layout, expected decision. */
static const tcase HE_CASES[] = {
    {"akuo", 1, 1}, {"tbh", 1, 1}, {",usv", 1, 1}, {"nv", 1, 1}, {"vhuo", 1, 1}, {"gfahu", 1, 1}, {"njac", 1, 1},
    {"hello", 1, 0}, {"test", 1, 0}, {"start", 1, 0}, {"cut", 1, 0}, {"the", 1, 0}, {"file.txt", 1, 0},
    {"strength", 1, 0}, {"do", 1, 0},
    {"יקךךם", 0, 1}, {"איק", 0, 1}, {"ןא", 0, 1}, {"'םרךג", 0, 1}, {"שלום", 0, 0}, {"דם", 0, 0}, {"יקר", 0, 0},
    {"מחשב", 0, 0}, {"תודה", 0, 0}, {"שד", 0, 0}, {"ג'ירפה", 0, 0}, {"ארץ", 0, 0}, {"שקל", 0, 0}, {"בשר", 0, 0},
    {"גשם", 0, 0}, {"ןאת", 0, 1}, {"apps", 1, 0}, {"attr", 1, 0},
};

static int tab_convert(const ls_char *s, int n, ls_char *out, int to_ru, int lang)
{
    static ls_char en[96], ru[96], ukr[96], heb[96];
    static int len;
    if (!len) {
        len = ls_from_utf8(TAB_EN, strlen(TAB_EN), en, 96);
        ls_from_utf8(TAB_RU, strlen(TAB_RU), ru, 96);
        ls_from_utf8(TAB_UK, strlen(TAB_UK), ukr, 96);
        ls_from_utf8(TAB_HE, strlen(TAB_HE), heb, 96);
    }
    const ls_char *xx = lang == LS_LANG_HE ? heb : lang == LS_LANG_UK ? ukr : ru;
    memcpy(out, s, (size_t)n * sizeof(ls_char));
    ls_map_text(out, n, to_ru ? en : xx, to_ru ? xx : en, len);
    return n;
}

int ls_selftest(char *report, int cap)
{
    int fails = 0, k = 0;
    report[0] = 0;
    const size_t n_ru = sizeof CASES / sizeof CASES[0], n_uk = sizeof UK_CASES / sizeof UK_CASES[0],
                 n_he = sizeof HE_CASES / sizeof HE_CASES[0];
    for (size_t i = 0; i < n_ru + n_uk + n_he; i++) {
        const int lang = i >= n_ru + n_uk ? LS_LANG_HE : i >= n_ru ? LS_LANG_UK : LS_LANG_RU;
        const tcase *t = lang == LS_LANG_HE ? &HE_CASES[i - n_ru - n_uk] : lang == LS_LANG_UK ? &UK_CASES[i - n_ru] : &CASES[i];
        ls_char typed[MAXW], alt[MAXW];
        char alt8[MAXW * 3];
        int n = ls_from_utf8(t->typed, strlen(t->typed), typed, MAXW);
        tab_convert(typed, n, alt, t->cur_is_en, lang);
        int got = t->cur_is_en ? ls_should_switch_lang(typed, n, alt, n, 1, lang)
                               : ls_should_switch_lang(alt, n, typed, n, 0, lang);
        alt8[ls_to_utf8(alt, n, alt8, (int)sizeof alt8 - 1)] = 0;
        if (got != t->expect)
            fails++;
        if (k < cap - 1)
            k += snprintf(report + k, (size_t)(cap - k), "%s %s %-12s -> %-14s %s\n", got == t->expect ? "ok  " : "FAIL",
                          lang == LS_LANG_HE ? "he" : lang == LS_LANG_UK ? "uk" : "ru", t->typed, alt8, got ? "switch" : "keep");
    }
    return fails;
}
