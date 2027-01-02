// FastRevers for macOS: fixes text typed in the wrong RU/EN keyboard layout.
// A menu bar app (FastRevers.app), no Hammerspoon or anything else needed.
//   Space / Return  - a word typed in the wrong layout is fixed automatically
//   Double Shift    - fix the last word (again - revert); with no fresh word, fix the selected text
#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CommonCrypto/CommonDigest.h>

#include "fr_ui.h"
#include "fr_verify.h"
#include "ls_core.h"

static const int64_t kMagic = 0x4C53;          // marks our own events so the tap skips them
static const double kTapMaxHold = 0.4;         // s: a longer Shift press is not a tap
static const double kDoubleTapGap = 0.4;       // s between the two taps
static const CGKeyCode kSpaceMark = 0xFFFF;    // a Space inside the word buffer
static const CGEventFlags kDeviceLShift = 0x02, kDeviceRShift = 0x04;
static const CGEventFlags kChordMask = kCGEventFlagMaskCommand | kCGEventFlagMaskControl | kCGEventFlagMaskAlternate;
enum { kMaxKeys = 100 };
enum { LangOther = 0, LangEn = 1, LangRu = 2, LangUk = 3, LangHe = 4 };  // Russian, Ukrainian, Hebrew pair with English
static BOOL IsOther(int lang) { return lang == LangRu || lang == LangUk || lang == LangHe; }

static const char *const kTerminals[] = {
    "terminal", "iterm2", "alacritty", "kitty", "wezterm", "wezterm-gui", "warp", "hyper", "ghostty", "tabby",
    "com.apple.terminal", "com.googlecode.iterm2", "org.alacritty", "net.kovidgoyal.kitty",
    "com.github.wez.wezterm", "dev.warp.warp-stable", "co.zeit.hyper", "com.mitchellh.ghostty", "org.tabby", NULL};

typedef struct {
    CGKeyCode code;
    bool shift, caps;
} LSKey;

static LSKey g_buf[kMaxKeys + 1];   // keys of the current word
static int g_len;
static NSString *g_bufSourceID;     // layout the word is being typed in
static id g_bufLayout;              // layout the word is shown in after our own fix
static NSString *g_lastAuto;        // the word as it was before the last auto-fix (learning on undo)
static BOOL g_shiftArmed;
static double g_shiftDownAt, g_lastTap;
static BOOL g_optAuto = YES, g_optShift = YES, g_ruUI, g_appExcluded, g_selBusy;
static BOOL g_optBackUndo;   // Delete right after an auto-fix brings the word back
static BOOL g_optTwoCaps;    // "HEllo" -> "Hello" after Space
static BOOL g_optSound;      // a short sound on every fix
static BOOL g_optRightCmd;   // a press of the right Command alone switches the layout
static BOOL g_rcmdArmed;
static double g_rcmdDownAt;
static CFMachPortRef g_tap;
static CGEventSourceRef g_src;
static NSArray *g_sources;          // enabled keyboard layouts (cached)
static NSString *g_excPath;
static NSDate *g_excDate;

static NSString *L(NSString *ru, NSString *en) { return g_ruUI ? ru : en; }

// ------------------------------------------------------------------ text helpers
static BOOL Utf16(NSString *s, unichar *out, int *n)
{
    if (s.length > 128) return NO;
    [s getCharacters:out range:NSMakeRange(0, s.length)];
    *n = (int)s.length;
    return YES;
}

static int ShouldSwitch(NSString *en, NSString *ru, BOOL curIsEn, int lang)
{
    unichar a[128], b[128];
    int na, nb;
    if (!Utf16(en, a, &na) || !Utf16(ru, b, &nb)) return 0;
    return ls_should_switch_lang(a, na, b, nb, curIsEn,
                                 lang == LangUk ? LS_LANG_UK : lang == LangHe ? LS_LANG_HE : LS_LANG_RU);
}

static BOOL NameExcluded(NSString *s)
{
    unichar b[128];
    int n;
    return s.length && Utf16(s, b, &n) && ls_app_excluded(b, n);
}

// ------------------------------------------------------------------ keyboard layouts
static NSString *SourceID(id s)
{
    return s ? (__bridge NSString *)TISGetInputSourceProperty((__bridge TISInputSourceRef)s, kTISPropertyInputSourceID)
             : nil;
}

static BOOL HasLayout(id s)
{
    return s && TISGetInputSourceProperty((__bridge TISInputSourceRef)s, kTISPropertyUnicodeKeyLayoutData) != NULL;
}

static int SourceLang(id s)
{
    NSString *sid = SourceID(s);
    if (!sid) return LangOther;
    if ([sid containsString:@"Russian"]) return LangRu;
    if ([sid containsString:@"Ukrainian"]) return LangUk;
    if ([sid containsString:@"Hebrew"]) return LangHe;
    if ([sid hasSuffix:@".US"] || [sid containsString:@".ABC"] || [sid containsString:@"USExtended"] ||
        [sid containsString:@"USInternational"] || [sid containsString:@"British"] ||
        [sid containsString:@"Australian"] || [sid hasSuffix:@"Canadian"] || [sid hasSuffix:@"Irish"] ||
        [sid containsString:@"Dvorak"] || [sid containsString:@"Colemak"])
        return LangEn;
    NSArray *langs = (__bridge NSArray *)TISGetInputSourceProperty((__bridge TISInputSourceRef)s,
                                                                    kTISPropertyInputSourceLanguages);
    NSString *first = langs.firstObject;
    if ([first hasPrefix:@"ru"]) return LangRu;
    if ([first hasPrefix:@"uk"]) return LangUk;
    if ([first hasPrefix:@"he"]) return LangHe;
    if ([first hasPrefix:@"en"]) return LangEn;
    return LangOther;
}

static NSArray *Sources(void)
{
    if (!g_sources) {
        NSDictionary *filter = @{
            (__bridge NSString *)kTISPropertyInputSourceCategory : (__bridge NSString *)kTISCategoryKeyboardInputSource,
            (__bridge NSString *)kTISPropertyInputSourceIsSelectCapable : @YES,
        };
        g_sources = CFBridgingRelease(TISCreateInputSourceList((__bridge CFDictionaryRef)filter, false)) ?: @[];
    }
    return g_sources;
}

static id CurrentSource(void) { return CFBridgingRelease(TISCopyCurrentKeyboardInputSource()); }

static NSString *g_lastOther;  // ID of the Russian, Ukrainian or Hebrew layout used last: it is the pair for English

// The English layout and the other one of the pair (Russian, Ukrainian or Hebrew). The active layout is preferred; with
// English active, the other one is the one used last, else the first in the list.
static void FindLayouts(id cur, id __strong *en, id __strong *ru)
{
    *en = nil;
    *ru = nil;
    id last = nil;
    for (id s in Sources()) {
        if (!HasLayout(s)) continue;
        int lang = SourceLang(s);
        if (lang == LangEn && !*en) *en = s;
        if (IsOther(lang) && !*ru) *ru = s;
        if (IsOther(lang) && g_lastOther && [SourceID(s) isEqualToString:g_lastOther]) last = s;
    }
    if (last) *ru = last;
    if (HasLayout(cur)) {
        int lang = SourceLang(cur);
        if (lang == LangEn) *en = cur;
        if (IsOther(lang)) {
            *ru = cur;
            g_lastOther = SourceID(cur);
        }
    }
}

static void Select(id s)
{
    if (s) TISSelectInputSource((__bridge TISInputSourceRef)s);
}

// Text the keys give in a layout.
static NSString *Render(const LSKey *keys, int n, id source)
{
    CFDataRef data = source ? (CFDataRef)TISGetInputSourceProperty((__bridge TISInputSourceRef)source,
                                                                    kTISPropertyUnicodeKeyLayoutData)
                            : NULL;
    if (!data) return nil;
    const UCKeyboardLayout *layout = (const UCKeyboardLayout *)CFDataGetBytePtr(data);
    NSMutableString *s = [NSMutableString string];
    for (int i = 0; i < n; i++) {
        if (keys[i].code == kSpaceMark) {
            [s appendString:@" "];
            continue;
        }
        UInt32 mods = (keys[i].shift ? shiftKey : 0) | (keys[i].caps ? alphaLock : 0);
        UInt32 dead = 0;
        UniChar chars[8];
        UniCharCount len = 0;
        if (UCKeyTranslate(layout, keys[i].code, kUCKeyActionDown, (mods >> 8) & 0xFF, LMGetKbdType(),
                           kUCKeyTranslateNoDeadKeysMask, &dead, 8, &len, chars) == noErr &&
            len > 0)
            [s appendString:[NSString stringWithCharacters:chars length:len]];
    }
    return s;
}

static BOOL IsCharKey(CGKeyCode c) { return c <= 35 || (c >= 37 && c <= 47) || c == 50; }

// Converts selected text key by key between the two layouts.
static NSString *MapText(NSString *text, id en, id ru, BOOL toRu)
{
    NSMutableString *from = [NSMutableString string], *to = [NSMutableString string];
    for (int shift = 0; shift < 2; shift++)
        for (CGKeyCode c = 0; c <= 50; c++) {
            if (!IsCharKey(c)) continue;
            LSKey k = {c, shift != 0, false};
            NSString *a = Render(&k, 1, en), *b = Render(&k, 1, ru);
            if (a.length == 1 && b.length == 1 && ![a isEqualToString:b]) {
                [from appendString:toRu ? a : b];
                [to appendString:toRu ? b : a];
            }
        }
    NSUInteger n = text.length;
    if (!n) return text;
    unichar *buf = malloc(n * sizeof(unichar)), *f = malloc(from.length * sizeof(unichar) + 2),
            *t = malloc(to.length * sizeof(unichar) + 2);
    [text getCharacters:buf range:NSMakeRange(0, n)];
    [from getCharacters:f range:NSMakeRange(0, from.length)];
    [to getCharacters:t range:NSMakeRange(0, to.length)];
    ls_map_text(buf, (int)n, f, t, (int)from.length);
    NSString *out = [NSString stringWithCharacters:buf length:n];
    free(buf);
    free(f);
    free(t);
    return out;
}

// ------------------------------------------------------------------ exceptions
static NSDate *ModDate(NSString *path)
{
    return [[NSFileManager.defaultManager attributesOfItemAtPath:path error:nil] fileModificationDate];
}

static void UpdateFrontApp(void)
{
    NSRunningApplication *app = NSWorkspace.sharedWorkspace.frontmostApplication;
    g_appExcluded = NameExcluded(app.localizedName) || NameExcluded(app.bundleIdentifier) ||
                    NameExcluded(app.executableURL.lastPathComponent);
}

static void EnsureExceptionsFile(void)
{
    NSFileManager *fm = NSFileManager.defaultManager;
    if ([fm fileExistsAtPath:g_excPath]) return;
    [fm createDirectoryAtPath:g_excPath.stringByDeletingLastPathComponent
        withIntermediateDirectories:YES attributes:nil error:nil];
    // words learned by the Hammerspoon version
    NSString *legacy = [NSHomeDirectory() stringByAppendingPathComponent:@".hammerspoon/LS_exceptions.txt"];
    if ([fm fileExistsAtPath:legacy] && [fm copyItemAtPath:legacy toPath:g_excPath error:nil]) return;
    NSString *head = L(@"# Исключения FastRevers. Одно слово в строке — оно не будет автоисправляться.\n"
                       @"# Строка вида @Имя программы отключает автопереключение в этой программе.\n",
                       @"# FastRevers exceptions. One word per line: it will not be auto-fixed.\n"
                       @"# A line like @App Name turns auto-switching off in that app.\n");
    [head writeToFile:g_excPath atomically:YES encoding:NSUTF8StringEncoding error:nil];
}

static void SettingsReload(void);

static void LoadExceptions(void)
{
    ls_exc_reset();
    for (int i = 0; kTerminals[i]; i++) ls_app_add_utf8(kTerminals[i]);
    NSData *d = [NSData dataWithContentsOfFile:g_excPath];
    if (d) ls_exc_load(d.bytes, d.length);
    g_excDate = ModDate(g_excPath);
    UpdateFrontApp();
    SettingsReload();
}

static void AddException(NSString *word)
{
    unichar b[128];
    int n;
    if (!word.length || !Utf16(word, b, &n) || ls_exc_has_word(b, n)) return;
    ls_exc_add_word(b, n);
    dispatch_async(dispatch_get_main_queue(), ^{
        EnsureExceptionsFile();
        NSMutableData *data = [NSMutableData dataWithContentsOfFile:g_excPath] ?: [NSMutableData data];
        if (data.length && ((const char *)data.bytes)[data.length - 1] != '\n') [data appendBytes:"\n" length:1];
        [data appendData:[[word stringByAppendingString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding]];
        [data writeToFile:g_excPath atomically:YES];
        g_excDate = ModDate(g_excPath);
        SettingsReload();
    });
}

// ------------------------------------------------------------------ synthetic input
static void Post(CGEventRef e)
{
    if (!e) return;
    CGEventSetIntegerValueField(e, kCGEventSourceUserData, kMagic);
    CGEventPost(kCGSessionEventTap, e);
    CFRelease(e);
}

static void PostKey(CGKeyCode code, CGEventFlags flags)
{
    CGEventRef d = CGEventCreateKeyboardEvent(g_src, code, true), u = CGEventCreateKeyboardEvent(g_src, code, false);
    if (d) CGEventSetFlags(d, flags);
    if (u) CGEventSetFlags(u, flags);
    Post(d);
    Post(u);
}

static void PostDeletes(NSUInteger n)
{
    for (NSUInteger i = 0; i < n; i++) PostKey(kVK_Delete, 0);
}

static void PostText(NSString *s)
{
    for (NSUInteger i = 0; i < s.length; i++) {
        UniChar c = [s characterAtIndex:i];
        if (c == ' ') {
            PostKey(kVK_Space, 0);
            continue;
        }
        CGEventRef d = CGEventCreateKeyboardEvent(g_src, 0, true), u = CGEventCreateKeyboardEvent(g_src, 0, false);
        if (d) {
            CGEventKeyboardSetUnicodeString(d, 1, &c);
            CGEventSetFlags(d, 0);
        }
        if (u) {
            CGEventKeyboardSetUnicodeString(u, 1, &c);
            CGEventSetFlags(u, 0);
        }
        Post(d);
        Post(u);
    }
}

// ------------------------------------------------------------------ fixing the selected text
static NSArray *SavePasteboard(NSPasteboard *pb)
{
    NSMutableArray *items = [NSMutableArray array];
    for (NSPasteboardItem *item in pb.pasteboardItems) {
        NSPasteboardItem *copy = [NSPasteboardItem new];
        for (NSPasteboardType type in item.types) {
            NSData *d = [item dataForType:type];
            if (d) [copy setData:d forType:type];
        }
        [items addObject:copy];
    }
    return items;
}

static void ConvertSelection(void)
{
    if (g_selBusy) return;
    id en, ru;
    FindLayouts(CurrentSource(), &en, &ru);
    if (!en || !ru) return;
    g_selBusy = YES;
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    NSArray *saved = SavePasteboard(pb);
    NSInteger count = pb.changeCount;
    PostKey(kVK_ANSI_C, kCGEventFlagMaskCommand);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.25 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (pb.changeCount == count) {  // nothing was selected
            g_selBusy = NO;
            return;
        }
        NSString *text = [pb stringForType:NSPasteboardTypeString];
        if (text.length) {
            unichar *b = malloc(text.length * sizeof(unichar));
            [text getCharacters:b range:NSMakeRange(0, text.length)];
            BOOL toRu = ls_latin_wins(b, (int)text.length) != 0;
            free(b);
            [pb clearContents];
            [pb setString:MapText(text, en, ru, toRu) forType:NSPasteboardTypeString];
            [pb setData:[NSData data] forType:@"org.nspasteboard.TransientType"];  // clipboard managers: skip it
            PostKey(kVK_ANSI_V, kCGEventFlagMaskCommand);
            Select(toRu ? ru : en);
        }
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.4 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            [pb clearContents];
            if (saved.count) {
                [saved.firstObject setData:[NSData data] forType:@"org.nspasteboard.TransientType"];
                [pb writeObjects:saved];
            }
            g_selBusy = NO;
        });
    });
}

// ------------------------------------------------------------------ typing tracker (runs inside the event tap)
static void ClearBuf(void)
{
    g_len = 0;
    g_bufSourceID = nil;
    g_bufLayout = nil;
    g_lastAuto = nil;
}

static BOOL EndsWithSpace(void) { return g_len > 0 && g_buf[g_len - 1].code == kSpaceMark; }

static void Push(CGKeyCode code, BOOL shift, BOOL caps)
{
    if (g_len < kMaxKeys) g_buf[g_len++] = (LSKey){code, shift, caps};
}

// Double Shift: retype the last word in the other layout, or fix the selection.
static void ManualConvert(void)
{
    BOOL any = NO;
    for (int i = 0; i < g_len; i++)
        if (g_buf[i].code != kSpaceMark) any = YES;
    if (!any) {
        ConvertSelection();
        return;
    }
    id cur = g_bufLayout ?: CurrentSource();
    id en, ru;
    FindLayouts(cur, &en, &ru);
    int lang = SourceLang(cur);
    if (!en || !ru || lang == LangOther) return;
    id from = lang == LangEn ? en : ru, next = lang == LangEn ? ru : en;
    NSString *old = Render(g_buf, g_len, from), *neu = Render(g_buf, g_len, next);
    if (!old || !neu) return;
    if (g_lastAuto) AddException(g_lastAuto);  // undoing an auto-fix teaches FastRevers the word
    g_lastAuto = nil;
    PostDeletes(old.length);
    PostText(neu);
    Select(next);
    g_bufLayout = next;
}

// Space / Return after a word: YES when the word was fixed (the key is swallowed and sent again).
static BOOL TryAuto(CGKeyCode tail, CGEventFlags flags)
{
    if (g_appExcluded) return NO;
    id cur = g_bufLayout ?: CurrentSource();
    id en, ru;
    FindLayouts(cur, &en, &ru);
    int lang = SourceLang(cur);
    if (!en || !ru || lang == LangOther) return NO;
    BOOL curIsEn = lang == LangEn;
    id from = curIsEn ? en : ru, alt = curIsEn ? ru : en;
    NSString *curText = Render(g_buf, g_len, from), *altText = Render(g_buf, g_len, alt);
    if (!curText || !altText ||
        !ShouldSwitch(curIsEn ? curText : altText, curIsEn ? altText : curText, curIsEn, SourceLang(ru)))
        return NO;
    PostDeletes(curText.length);
    PostText(altText);
    PostKey(tail, flags & (kCGEventFlagMaskShift | kCGEventFlagMaskAlphaShift));
    Select(alt);
    if (g_optSound) dispatch_async(dispatch_get_main_queue(), ^{ NSBeep(); });
    if (tail == kVK_Space) {
        g_lastAuto = curText.lowercaseString;
        Push(kSpaceMark, NO, NO);
        g_bufLayout = alt;
    }
    return YES;
}

// Space after a word like "HEllo": YES when it was fixed to "Hello" (the Space is swallowed and sent again).
static BOOL TryTwoCaps(CGEventFlags flags)
{
    if (g_appExcluded) return NO;
    NSString *w = Render(g_buf, g_len, g_bufLayout ?: CurrentSource());
    if (w.length < 4) return NO;
    NSCharacterSet *up = NSCharacterSet.uppercaseLetterCharacterSet, *low = NSCharacterSet.lowercaseLetterCharacterSet;
    for (NSUInteger i = 0; i < w.length; i++)
        if (![(i < 2 ? up : low) characterIsMember:[w characterAtIndex:i]]) return NO;  // exactly two capitals
    NSString *fixed = [[w substringToIndex:1] stringByAppendingString:[w substringFromIndex:1].lowercaseString];
    unichar b[128];
    int n = 0;
    NSString *lw = w.lowercaseString;
    if (Utf16(lw, b, &n) && ls_exc_has_word(b, n)) return NO;
    PostDeletes(w.length);
    PostText(fixed);
    PostKey(kVK_Space, flags & (kCGEventFlagMaskShift | kCGEventFlagMaskAlphaShift));
    if (g_optSound) dispatch_async(dispatch_get_main_queue(), ^{ NSBeep(); });
    Push(kSpaceMark, NO, NO);
    return YES;
}

// The next enabled layout after the current one.
static void SwitchToNext(void)
{
    NSArray *all = Sources();
    if (all.count < 2) return;
    NSString *cur = SourceID(CurrentSource());
    NSUInteger i = 0;
    for (; i < all.count; i++)
        if ([SourceID(all[i]) isEqualToString:cur]) break;
    Select(all[(i + 1) % all.count]);
    ClearBuf();
}

static BOOL OnEvent(CGEventType type, CGEventRef e)
{
    if (type == kCGEventLeftMouseDown || type == kCGEventRightMouseDown || type == kCGEventOtherMouseDown) {
        ClearBuf();  // the caret may have moved
        g_shiftArmed = NO;
        g_lastTap = 0;
        return NO;
    }
    CGEventFlags f = CGEventGetFlags(e);
    CGKeyCode code = (CGKeyCode)CGEventGetIntegerValueField(e, kCGKeyboardEventKeycode);
    double now = CFAbsoluteTimeGetCurrent();
    if (type == kCGEventFlagsChanged) {
        if (code == kVK_Shift || code == kVK_RightShift) {
            CGEventFlags mine = code == kVK_Shift ? kDeviceLShift : kDeviceRShift;
            CGEventFlags other = code == kVK_Shift ? kDeviceRShift : kDeviceLShift;
            BOOL down = (f & mine) || ((f & kCGEventFlagMaskShift) && !(f & (kDeviceLShift | kDeviceRShift)));
            if (down) {
                g_shiftArmed = !(f & kChordMask) && !(f & other);
                g_shiftDownAt = now;
                if (!g_shiftArmed) g_lastTap = 0;
            } else {
                BOOL tap = g_shiftArmed && now - g_shiftDownAt <= kTapMaxHold;
                g_shiftArmed = NO;
                if (tap && g_optShift) {
                    if (g_lastTap > 0 && now - g_lastTap <= kDoubleTapGap) {
                        g_lastTap = 0;
                        ManualConvert();
                    } else {
                        g_lastTap = now;
                    }
                } else {
                    g_lastTap = 0;
                }
            }
        } else {  // Command, Option, Control, Caps Lock, Fn
            g_shiftArmed = NO;
            g_lastTap = 0;
            if (code == kVK_RightCommand && g_optRightCmd) {
                if (f & kCGEventFlagMaskCommand) {  // pressed
                    g_rcmdArmed = !(f & (kCGEventFlagMaskShift | kCGEventFlagMaskControl | kCGEventFlagMaskAlternate));
                    g_rcmdDownAt = now;
                } else {
                    if (g_rcmdArmed && now - g_rcmdDownAt <= kTapMaxHold)
                        dispatch_async(dispatch_get_main_queue(), ^{ SwitchToNext(); });
                    g_rcmdArmed = NO;
                }
            } else {
                g_rcmdArmed = NO;
            }
        }
        return NO;
    }

    // key down
    g_shiftArmed = NO;
    g_lastTap = 0;
    g_rcmdArmed = NO;  // Command was part of a shortcut
    if (f & kChordMask) {
        ClearBuf();
        return NO;
    }
    if (code == kVK_Delete) {
        if (g_optBackUndo && g_lastAuto && EndsWithSpace()) {
            // Delete right after an auto-fix: it removes the Space, then the word comes back as typed
            g_len--;
            dispatch_async(dispatch_get_main_queue(), ^{ ManualConvert(); });
            return NO;
        }
        if (g_len) g_len--;
        g_lastAuto = nil;
        return NO;
    }
    if (code == kVK_Space) {
        if (!g_len) return NO;
        if (!EndsWithSpace() && g_optAuto && TryAuto(kVK_Space, f)) return YES;
        if (!EndsWithSpace() && g_optTwoCaps && TryTwoCaps(f)) return YES;
        Push(kSpaceMark, NO, NO);
        return NO;
    }
    if (code == kVK_Return || code == kVK_ANSI_KeypadEnter) {
        BOOL done = g_len && !EndsWithSpace() && g_optAuto && TryAuto(code, f);
        ClearBuf();
        return done;
    }
    if (IsCharKey(code)) {
        NSString *curID = SourceID(CurrentSource());
        NSString *expected = g_bufLayout ? SourceID(g_bufLayout) : g_bufSourceID;
        if (EndsWithSpace() || g_len >= kMaxKeys || (expected && ![expected isEqualToString:curID]))
            ClearBuf();  // a new word, or the layout was switched in the middle of one
        g_lastAuto = nil;
        g_bufLayout = nil;
        g_bufSourceID = curID;
        Push(code, (f & kCGEventFlagMaskShift) != 0, (f & kCGEventFlagMaskAlphaShift) != 0);
        return NO;
    }
    ClearBuf();  // arrows, Tab, Escape...: the caret moved or the word ended
    return NO;
}

static CGEventRef TapCallback(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *info)
{
    (void)proxy;
    (void)info;
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
        if (g_tap) CGEventTapEnable(g_tap, true);
        return event;
    }
    if (CGEventGetIntegerValueField(event, kCGEventSourceUserData) == kMagic) return event;
    BOOL swallow;
    @autoreleasepool {
        swallow = OnEvent(type, event);
    }
    return swallow ? NULL : event;
}

static BOOL StartTap(void)
{
    if (g_tap) return YES;
    CGEventMask mask = CGEventMaskBit(kCGEventKeyDown) | CGEventMaskBit(kCGEventFlagsChanged) |
                       CGEventMaskBit(kCGEventLeftMouseDown) | CGEventMaskBit(kCGEventRightMouseDown) |
                       CGEventMaskBit(kCGEventOtherMouseDown);
    g_tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap, kCGEventTapOptionDefault, mask, TapCallback,
                             NULL);
    if (!g_tap) return NO;
    CFRunLoopSourceRef src = CFMachPortCreateRunLoopSource(NULL, g_tap, 0);
    CFRunLoopAddSource(CFRunLoopGetMain(), src, kCFRunLoopCommonModes);
    CFRelease(src);
    CGEventTapEnable(g_tap, true);
    return YES;
}

static BOOL Trusted(BOOL prompt)
{
    NSDictionary *o = @{(__bridge NSString *)kAXTrustedCheckOptionPrompt : @(prompt)};
    return AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)o);
}

// ------------------------------------------------------------------ menu bar icon: "FR" in a rounded badge
static NSImage *StatusImage(void)
{
    NSImage *img = [NSImage imageWithSize:NSMakeSize(22, 16)
                                  flipped:NO
                           drawingHandler:^BOOL(NSRect r) {
                               (void)r;
                               NSRect box = NSMakeRect(1.5, 1, 19, 14);
                               [NSColor.blackColor setFill];
                               [[NSBezierPath bezierPathWithRoundedRect:box xRadius:3.5 yRadius:3.5] fill];
                               CGContextRef ctx = NSGraphicsContext.currentContext.CGContext;
                               CGContextSetBlendMode(ctx, kCGBlendModeDestinationOut);  // letters cut out
                               NSDictionary *a = @{
                                   NSFontAttributeName : [NSFont systemFontOfSize:10 weight:NSFontWeightBold],
                                   NSForegroundColorAttributeName : NSColor.blackColor,
                               };
                               NSAttributedString *s = [[NSAttributedString alloc] initWithString:@"FR"
                                                                                       attributes:a];
                               NSSize sz = s.size;
                               [s drawAtPoint:NSMakePoint(NSMidX(box) - sz.width / 2, NSMidY(box) - sz.height / 2)];
                               CGContextSetBlendMode(ctx, kCGBlendModeNormal);
                               return YES;
                           }];
    img.template = YES;
    return img;
}

// ------------------------------------------------------------------ start at login (a LaunchAgent)
static NSString *AgentPath(void)
{
    return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/LaunchAgents/io.github.u-said.ls.plist"];
}

static BOOL Translocated(void) { return [NSBundle.mainBundle.bundlePath containsString:@"/AppTranslocation/"]; }

static BOOL LoginEnabled(void)
{
    NSDictionary *d = [NSDictionary dictionaryWithContentsOfFile:AgentPath()];
    return [[d[@"ProgramArguments"] firstObject] isEqual:NSBundle.mainBundle.executablePath];
}

static void ShowAlert(NSString *title, NSString *text)
{
    [NSApp activateIgnoringOtherApps:YES];
    NSAlert *a = [NSAlert new];
    a.messageText = title;
    a.informativeText = text;
    [a runModal];
}

static NSString *MoveToApplicationsText(void)
{
    return L(@"macOS запустила FastRevers из временной копии. Перетащите FastRevers.app в папку «Программы» и откройте его оттуда.",
             @"macOS started FastRevers from a temporary copy. Drag FastRevers.app to the Applications folder and open it from there.");
}

static void SetLogin(BOOL on)
{
    NSString *path = AgentPath();
    if (!on) {
        [NSFileManager.defaultManager removeItemAtPath:path error:nil];
        return;
    }
    if (Translocated()) {
        ShowAlert(L(@"Сначала перенесите FastRevers в «Программы»", @"Move FastRevers to Applications first"), MoveToApplicationsText());
        return;
    }
    [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent
                            withIntermediateDirectories:YES attributes:nil error:nil];
    NSDictionary *agent = @{
        @"Label" : @"io.github.u-said.ls",
        @"ProgramArguments" : @[ NSBundle.mainBundle.executablePath ],
        @"RunAtLoad" : @YES,
        @"ProcessType" : @"Interactive",
        @"LimitLoadToSessionType" : @"Aqua",
        @"AssociatedBundleIdentifiers" : @[ NSBundle.mainBundle.bundleIdentifier ?: @"io.github.u-said.ls" ],
    };
    [agent writeToFile:path atomically:YES];
}

// Older names of the app: 2.1.x was LiteSwitcher.app, 2.0.x was LS.app (same bundle id, so settings carry over).
static BOOL IsOldApp(NSString *bundleName)
{
    return [bundleName isEqualToString:@"LiteSwitcher.app"] || [bundleName isEqualToString:@"LS.app"];
}

// An older version registered the login item with its own path: point it at this app.
static void AdoptOldLogin(void)
{
    NSDictionary *d = [NSDictionary dictionaryWithContentsOfFile:AgentPath()];
    NSString *old = [d[@"ProgramArguments"] firstObject];
    if ([old isKindOfClass:NSString.class] && !Translocated() &&
        ([old hasSuffix:@"/LiteSwitcher.app/Contents/MacOS/LiteSwitcher"] || [old hasSuffix:@"/LS.app/Contents/MacOS/LS"]))
        SetLogin(YES);
}

// ------------------------------------------------------------------ the app
// ------------------------------------------------------------------ update check
// Owner's rule (12.12.2026): a check for a new version at least every 12 hours and an update in one click.
// The check runs only after the user said yes (window at first start, or the menu): a plain GET of
// fastrevers.com/version.json with the User-Agent "FastRevers", no cookies, nothing typed, no identifiers.
// The update itself comes from our site, or from GitHub if that fails, and is checked against the SHA-256 in version.json.
static NSString *const kVersionURL = @"https://fastrevers.com/version.json";
static NSString *const kReleaseBases[] = {@"https://dl.fastrevers.com/",
                                          @"https://github.com/U-Said/FastRevers/releases/download/"};
static NSString *const kZipName = @"FastRevers-macOS.zip";
static const NSTimeInterval kUpdateEvery = 12 * 3600, kUpdateNotBefore = 120;
static NSString *g_updLatest;        // newer version found, nil if none
static NSDictionary *g_updFiles;     // file name -> SHA-256, from the same version.json
static NSDictionary *g_updSigs;     // file name + ".sig" -> signature (core/fr_verify.h)
static BOOL g_updBusy;
static BOOL g_updPending;  // found by a scheduled check with "Install updates automatically" on: installed when idle
static BOOL g_updQuiet;    // the running update was started by itself: on failure the usual offer, not an error
static void OfferUpdate(void);
static NSDate *g_started;

static NSURLSession *UpdateSession(void)
{
    static NSURLSession *s;
    if (!s) {
        NSURLSessionConfiguration *c = NSURLSessionConfiguration.ephemeralSessionConfiguration;
        c.HTTPAdditionalHeaders = @{@"User-Agent" : @"FastRevers"};  // the name only: no version, no system
        c.HTTPCookieAcceptPolicy = NSHTTPCookieAcceptPolicyNever;
        c.HTTPShouldSetCookies = NO;
        c.URLCache = nil;
        c.timeoutIntervalForRequest = 30;
        s = [NSURLSession sessionWithConfiguration:c];
    }
    return s;
}

static int CompareVersions(NSString *a, NSString *b)
{
    return (int)[a compare:b options:NSNumericSearch];
}

static NSString *Sha256(NSString *path)
{
    NSData *d = [NSData dataWithContentsOfFile:path options:NSDataReadingMappedIfSafe error:nil];
    if (!d) return nil;
    unsigned char out[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(d.bytes, (CC_LONG)d.length, out);
    NSMutableString *hex = [NSMutableString string];
    for (int i = 0; i < CC_SHA256_DIGEST_LENGTH; i++) [hex appendFormat:@"%02x", out[i]];
    return hex;
}

// Installed with Homebrew: brew keeps track of the version, so only its command is shown.
static BOOL FromHomebrew(void)
{
    NSFileManager *fm = NSFileManager.defaultManager;
    return [fm fileExistsAtPath:@"/opt/homebrew/Caskroom/fastrevers"] || [fm fileExistsAtPath:@"/usr/local/Caskroom/fastrevers"];
}

static void OpenReleases(void)
{
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"https://github.com/U-Said/FastRevers/releases/latest"]];
}

static void UpdateFailed(NSString *why)
{
    if (g_updQuiet) {
        g_updQuiet = NO;
        OfferUpdate();
        return;
    }
    [NSApp activateIgnoringOtherApps:YES];
    NSAlert *a = [NSAlert new];
    a.messageText = L(@"FastRevers не обновился", @"FastRevers was not updated");
    a.informativeText = [why stringByAppendingString:L(@"\n\nМожно скачать новую версию со страницы выпусков на GitHub.",
                                                       @"\n\nYou can download the new version from the releases page on GitHub.")];
    [a addButtonWithTitle:L(@"Открыть страницу", @"Open the page")];
    [a addButtonWithTitle:L(@"Закрыть", @"Close")];
    if ([a runModal] == NSAlertFirstButtonReturn) OpenReleases();
}

// Replaces the running app with the new one and starts it; this copy quits. The new copy waits for it.
static void Replace(NSString *freshApp)
{
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *app = NSBundle.mainBundle.bundlePath;
    NSString *old = [app stringByAppendingString:@".old"];
    [fm removeItemAtPath:old error:nil];
    if (![fm moveItemAtPath:app toPath:old error:nil]) {
        UpdateFailed(L(@"Нет прав на запись в папку программы.", @"The app folder is not writable."));
        return;
    }
    if (![fm moveItemAtPath:freshApp toPath:app error:nil]) {
        [fm moveItemAtPath:old toPath:app error:nil];
        UpdateFailed(L(@"Не удалось заменить программу.", @"Could not replace the app."));
        return;
    }
    [fm removeItemAtPath:old error:nil];  // the running code stays mapped; the files are no longer needed
    NSTask *t = [NSTask new];
    t.launchPath = @"/usr/bin/open";
    t.arguments = @[ @"-n", app, @"--args", @"--after-update",
                     [NSString stringWithFormat:@"%d", NSProcessInfo.processInfo.processIdentifier] ];
    @try {
        [t launch];
    } @catch (NSException *e) {
        UpdateFailed(L(@"Не удалось запустить новую версию.", @"Could not start the new version."));
        return;
    }
    [NSApp terminate:nil];
}

// Downloads the archive from kReleaseBases[i]; if that fails or the SHA-256 is wrong, from the next address.
static void DownloadUpdate(NSUInteger i, NSString *version, NSString *want)
{
    NSURL *url = [NSURL URLWithString:[NSString stringWithFormat:@"%@v%@/%@", kReleaseBases[i], version, kZipName]];
    [[UpdateSession() downloadTaskWithURL:url
                        completionHandler:^(NSURL *file, NSURLResponse *resp, NSError *err) {
                            NSString *error = nil, *fresh = nil;
                            BOOL verified = NO;
                            NSFileManager *fm = NSFileManager.defaultManager;
                            NSString *dir = [NSTemporaryDirectory() stringByAppendingPathComponent:@"FastRevers-update"];
                            [fm removeItemAtPath:dir error:nil];
                            [fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
                            NSString *zip = [dir stringByAppendingPathComponent:kZipName];
                            if (err || !file || ((NSHTTPURLResponse *)resp).statusCode != 200 ||
                                ![fm moveItemAtPath:file.path toPath:zip error:nil])
                                error = L(@"Не удалось скачать обновление.", @"Could not download the update.");
                            else if (![Sha256(zip) isEqualToString:want])
                                error = L(@"Контрольная сумма скачанного архива не совпала.", @"The checksum of the download does not match.");
                            else {
                                verified = YES;  // from here on another address cannot help
                                NSTask *t = [NSTask new];
                                t.launchPath = @"/usr/bin/ditto";
                                t.arguments = @[ @"-x", @"-k", zip, dir ];
                                @try {
                                    [t launch];
                                    [t waitUntilExit];
                                } @catch (NSException *e) {
                                }
                                fresh = [dir stringByAppendingPathComponent:@"FastRevers.app"];
                                if (t.terminationStatus != 0 || ![fm fileExistsAtPath:fresh])
                                    error = L(@"Не удалось распаковать архив.", @"Could not unpack the archive.");
                            }
                            dispatch_async(dispatch_get_main_queue(), ^{
                                if (error && !verified && i + 1 < sizeof kReleaseBases / sizeof *kReleaseBases) {
                                    DownloadUpdate(i + 1, version, want);
                                    return;
                                }
                                g_updBusy = NO;
                                if (error) UpdateFailed(error);
                                else Replace(fresh);
                            });
                        }] resume];
}

static void InstallUpdate(void)
{
    if (!g_updLatest || g_updBusy) return;
    if (FromHomebrew()) {
        [NSApp activateIgnoringOtherApps:YES];
        NSAlert *a = [NSAlert new];
        a.messageText = [NSString stringWithFormat:L(@"Вышла FastRevers %@", @"FastRevers %@ is out"), g_updLatest];
        a.informativeText = L(@"FastRevers установлен через Homebrew. Обновите его командой:\n\nbrew upgrade --cask fastrevers",
                              @"FastRevers was installed with Homebrew. Update it with this command:\n\nbrew upgrade --cask fastrevers");
        [a addButtonWithTitle:L(@"Скопировать команду", @"Copy the command")];
        [a addButtonWithTitle:L(@"Закрыть", @"Close")];
        if ([a runModal] == NSAlertFirstButtonReturn) {
            [NSPasteboard.generalPasteboard clearContents];
            [NSPasteboard.generalPasteboard setString:@"brew upgrade --cask fastrevers" forType:NSPasteboardTypeString];
        }
        return;
    }
    NSString *want = [g_updFiles[kZipName] lowercaseString];
    if (want.length != 64) {
        UpdateFailed(L(@"В сведениях о версии нет контрольной суммы.", @"The version info has no checksum."));
        return;
    }
    id sig = g_updSigs[[kZipName stringByAppendingString:@".sig"]];
    if (![sig isKindOfClass:NSString.class] ||
        !fr_update_signed(g_updLatest.UTF8String, kZipName.UTF8String, want.UTF8String, [sig UTF8String])) {
        UpdateFailed(L(@"Подпись обновления не подтверждена.", @"The signature of the update is not valid."));
        return;
    }
    g_updBusy = YES;
    DownloadUpdate(0, g_updLatest, want);
}

static void OfferUpdate(void)
{
    [NSApp activateIgnoringOtherApps:YES];
    NSAlert *a = [NSAlert new];
    a.messageText = [NSString stringWithFormat:L(@"Вышла FastRevers %@", @"FastRevers %@ is out"), g_updLatest];
    a.informativeText = [NSString stringWithFormat:L(@"У вас версия %s. После обновления macOS может снова попросить "
                                                     @"«Универсальный доступ» для FastRevers.",
                                                     @"You have version %s. After the update macOS may ask again for "
                                                     @"Accessibility access for FastRevers."),
                                                   LS_VERSION];
    [a addButtonWithTitle:L(@"Обновить", @"Update")];
    [a addButtonWithTitle:L(@"Позже", @"Later")];
    if ([a runModal] == NSAlertFirstButtonReturn) InstallUpdate();
}

static void CheckForUpdate(BOOL manual)
{
    if (g_updBusy) return;
    g_updBusy = YES;
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    [ud setDouble:NSDate.date.timeIntervalSince1970 forKey:@"updateLast"];
    [[UpdateSession() dataTaskWithURL:[NSURL URLWithString:kVersionURL]
                    completionHandler:^(NSData *data, NSURLResponse *resp, NSError *err) {
                        NSDictionary *j = nil;
                        if (!err && data && ((NSHTTPURLResponse *)resp).statusCode == 200 && data.length < 65536) {
                            id o = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
                            if ([o isKindOfClass:NSDictionary.class]) j = o;
                        }
                        dispatch_async(dispatch_get_main_queue(), ^{
                            g_updBusy = NO;
                            NSString *v = [j[@"version"] isKindOfClass:NSString.class] ? j[@"version"] : nil;
                            if (v && CompareVersions(v, @LS_VERSION) > 0) {
                                g_updLatest = v;
                                g_updFiles = [j[@"files"] isKindOfClass:NSDictionary.class] ? j[@"files"] : nil;
                                g_updSigs = [j[@"signatures"] isKindOfClass:NSDictionary.class] ? j[@"signatures"] : nil;
                                if (!manual && [ud boolForKey:@"updateAuto"] && !FromHomebrew()) {
                                    g_updPending = YES;  // UpdateTick installs it when nobody is typing
                                } else if (manual || ![[ud stringForKey:@"updateShown"] isEqualToString:v]) {
                                    [ud setObject:v forKey:@"updateShown"];  // once per version without asking
                                    OfferUpdate();
                                }
                            } else if (manual) {
                                ShowAlert(v ? L(@"Обновлений нет", @"No updates") : L(@"Не удалось проверить обновления", @"Could not check for updates"),
                                          v ? [NSString stringWithFormat:L(@"У вас последняя версия FastRevers %s.", @"You have the latest version, FastRevers %s."), LS_VERSION]
                                            : L(@"Нет связи с fastrevers.com. Попробуйте позже.", @"fastrevers.com could not be reached. Try again later."));
                            }
                        });
                    }] resume];
}

static void UpdateTick(void)
{
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    if (![ud boolForKey:@"updateCheck"] || g_updBusy || -g_started.timeIntervalSinceNow < kUpdateNotBefore) return;
    if (g_updPending) {
        // FastRevers restarts in a second: only after a minute without keyboard and mouse
        if (CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateHIDSystemState, kCGAnyInputEventType) < 60) return;
        g_updPending = NO;
        g_updQuiet = YES;
        InstallUpdate();
        return;
    }
    double last = [ud doubleForKey:@"updateLast"], now = NSDate.date.timeIntervalSince1970;
    if (now - last >= kUpdateEvery || now < last) CheckForUpdate(NO);
}

static void AskUpdateConsent(void)
{
    [NSApp activateIgnoringOtherApps:YES];
    NSAlert *a = [NSAlert new];
    a.messageText = L(@"Проверять новые версии FastRevers?", @"Check for new versions of FastRevers?");
    a.informativeText = L(@"Раз в 12 часов программа будет узнавать на fastrevers.com номер последней версии. Набранный "
                          @"текст, настройки и исключения никуда не отправляются. Изменить можно в меню.",
                          @"Every 12 hours FastRevers will look up the latest version number on fastrevers.com. Nothing you "
                          @"type, no settings and no exceptions are sent. You can change this in the menu.");
    [a addButtonWithTitle:L(@"Проверять", @"Check")];
    [a addButtonWithTitle:L(@"Не сейчас", @"Not now")];
    [NSUserDefaults.standardUserDefaults setBool:[a runModal] == NSAlertFirstButtonReturn forKey:@"updateCheck"];
}

// ------------------------------------------------------------------ settings window
// core/fr_ui.c decides what is shown and what a click does; here are the window, the drawing and the settings.
static FrUi g_ui;
static BOOL g_uiOpen;
static int g_uiLogin;  // "Open at login", read once: not at every drawing
static NSWindow *g_uiWindow;

static NSColor *Rgb(uint32_t c)
{
    return [NSColor colorWithSRGBRed:((c >> 16) & 255) / 255.0 green:((c >> 8) & 255) / 255.0 blue:(c & 255) / 255.0 alpha:1];
}

static void UiRect(void *ctx, float x, float y, float w, float h, float r, int corners, uint32_t rgb)
{
    (void)ctx;
    if (w <= 0 || h <= 0) return;
    [Rgb(rgb) setFill];
    if (r <= 0) {
        NSRectFill(NSMakeRect(x, y, w, h));
        return;
    }
    if (corners == FR_ROUND_ALL) {
        r = MIN(r, MIN(w, h) / 2);
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x, y, w, h) xRadius:r yRadius:r] fill];
        return;
    }
    r = MIN(r, MIN(w / 2, h));  // two round corners: a taller shape, cut
    [NSGraphicsContext saveGraphicsState];
    NSRectClip(NSMakeRect(x, y, w, h));
    NSRect full = corners == FR_ROUND_TOP ? NSMakeRect(x, y, w, h + 2 * r) : NSMakeRect(x, y - 2 * r, w, h + 2 * r);
    [[NSBezierPath bezierPathWithRoundedRect:full xRadius:r yRadius:r] fill];
    [NSGraphicsContext restoreGraphicsState];
}

static NSDictionary *UiFont(float size, int bold, uint32_t rgb)
{
    return @{NSFontAttributeName : [NSFont systemFontOfSize:size weight:bold ? (size > 30 ? NSFontWeightBold : NSFontWeightSemibold)
                                                                          : NSFontWeightRegular],
             NSForegroundColorAttributeName : Rgb(rgb)};
}

static float UiWidth(void *ctx, const char *s, float size, int bold)
{
    (void)ctx;
    return (float)[@(s) sizeWithAttributes:UiFont(size, bold, 0)].width;
}

static void UiText(void *ctx, float x, float y, const char *s, float size, int bold, uint32_t rgb, int align)
{
    (void)ctx;
    NSString *t = @(s);
    if (!t.length) return;
    NSDictionary *a = UiFont(size, bold, rgb);
    NSSize z = [t sizeWithAttributes:a];
    double left = align == FR_ALIGN_CENTER ? x - z.width / 2 : align == FR_ALIGN_RIGHT ? x - z.width : x;
    [t drawAtPoint:NSMakePoint(left, y - z.height / 2) withAttributes:a];
}

static BOOL g_uiClipped;
static void UiClip(void *ctx, float x, float y, float w, float h)
{
    (void)ctx;
    if (g_uiClipped) [NSGraphicsContext restoreGraphicsState];
    g_uiClipped = w >= 0;
    if (!g_uiClipped) return;
    [NSGraphicsContext saveGraphicsState];
    NSRectClip(NSMakeRect(x, y, w, h));
}

static const FrDraw kUiDraw = {NULL, UiRect, UiText, UiWidth, UiClip};

static int UiGet(int o)
{
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    switch (o) {
    case FR_AUTO: return g_optAuto;
    case FR_SHIFT: return g_optShift;
    case FR_BACKUNDO: return g_optBackUndo;
    case FR_TWOCAPS: return g_optTwoCaps;
    case FR_SOUND: return g_optSound;
    case FR_RCMD: return g_optRightCmd;
    case FR_START: return g_uiLogin;
    case FR_UPD: return [ud boolForKey:@"updateCheck"];
    case FR_UPDAUTO: return [ud boolForKey:@"updateAuto"];
    }
    return 0;
}

static void UiSet(int o, int on)
{
    NSString *key = nil;
    switch (o) {
    case FR_AUTO: g_optAuto = on; key = @"auto"; break;
    case FR_SHIFT: g_optShift = on; key = @"doubleShift"; break;
    case FR_BACKUNDO: g_optBackUndo = on; key = @"backspaceUndo"; break;
    case FR_TWOCAPS: g_optTwoCaps = on; key = @"twoCapitals"; break;
    case FR_SOUND: g_optSound = on; key = @"sound"; break;
    case FR_RCMD: g_optRightCmd = on; key = @"rightCommandSwitch"; break;
    case FR_UPD: key = @"updateCheck"; break;
    case FR_UPDAUTO: key = @"updateAuto"; break;
    case FR_START:
        SetLogin(on);
        g_uiLogin = LoginEnabled();
        return;
    }
    if (key) [NSUserDefaults.standardUserDefaults setBool:on forKey:key];
}

static void UiAct(int what)
{
    NSURL *url = nil;
    switch (what) {
    case FR_DO_CHECKNOW: CheckForUpdate(YES); return;
    case FR_DO_OPENEXC:
        EnsureExceptionsFile();
        url = [NSURL fileURLWithPath:g_excPath];
        break;
    case FR_DO_DONATE: url = [NSURL URLWithString:@LS_DONATE_URL]; break;
    case FR_DO_PRIVACY: url = [NSURL URLWithString:@LS_PRIVACY_URL]; break;
    case FR_DO_SITE: url = [NSURL URLWithString:@"https://fastrevers.com"]; break;
    }
    if (url) [NSWorkspace.sharedWorkspace openURL:url];
}

static char *UiExcRead(size_t *len)
{
    NSData *d = [NSData dataWithContentsOfFile:g_excPath];
    char *p = d ? malloc(d.length + 1) : NULL;
    if (!p) return NULL;
    memcpy(p, d.bytes, d.length);
    *len = d.length;
    return p;
}

static void UiExcWrite(const char *data, size_t len)
{
    EnsureExceptionsFile();  // also makes the folder
    [[NSData dataWithBytes:data length:len] writeToFile:g_excPath atomically:YES];
    LoadExceptions();
}

static FrHost g_uiHost = {.version = LS_VERSION, .get = UiGet, .set = UiSet, .act = UiAct, .exc_read = UiExcRead,
                          .exc_write = UiExcWrite};

static void UiPrepare(void)
{
    g_uiHost.has = 1 << FR_AUTO | 1 << FR_SHIFT | 1 << FR_BACKUNDO | 1 << FR_TWOCAPS | 1 << FR_SOUND | 1 << FR_RCMD |
                   1 << FR_START | 1 << FR_UPD | FR_HAS_CHECKNOW | FR_ON_MAC;
    if (!FromHomebrew()) g_uiHost.has |= 1 << FR_UPDAUTO;  // Homebrew updates FastRevers itself
    g_uiHost.ru = g_ruUI;
    g_uiHost.calm = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
}

static double UiNow(void) { return NSProcessInfo.processInfo.systemUptime * 1000; }

@interface FRBoardView : NSView
@end

@implementation FRBoardView {
    NSTimer *_timer;
    NSTrackingArea *_area;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }

- (void)drawRect:(NSRect)r
{
    (void)r;
    if (!g_uiOpen) return;
    BOOL moving = fr_ui_draw(&g_ui, &kUiDraw, (float)self.bounds.size.width, (float)self.bounds.size.height, UiNow()) != 0;
    if (moving && !_timer) {
        __weak FRBoardView *me = self;
        _timer = [NSTimer scheduledTimerWithTimeInterval:1.0 / 60 repeats:YES block:^(NSTimer *t) {
            if (me) me.needsDisplay = YES;
            else [t invalidate];
        }];
    } else if (!moving) {
        [_timer invalidate];
        _timer = nil;
    }
}

- (void)updateTrackingAreas
{
    [super updateTrackingAreas];
    if (_area) [self removeTrackingArea:_area];
    _area = [[NSTrackingArea alloc] initWithRect:self.bounds
                                         options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow
                                           owner:self
                                        userInfo:nil];
    [self addTrackingArea:_area];
}

- (void)mouseDown:(NSEvent *)e
{
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    fr_ui_click(&g_ui, (float)p.x, (float)p.y);
    self.needsDisplay = YES;
}

- (void)mouseMoved:(NSEvent *)e
{
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    if (fr_ui_hover(&g_ui, (float)p.x, (float)p.y)) self.needsDisplay = YES;
}

- (void)mouseExited:(NSEvent *)e
{
    (void)e;
    if (fr_ui_hover(&g_ui, -1, -1)) self.needsDisplay = YES;
}

- (void)scrollWheel:(NSEvent *)e
{
    fr_ui_wheel(&g_ui, (float)(-e.scrollingDeltaY * (e.hasPreciseScrollingDeltas ? 1 : 16)));
    self.needsDisplay = YES;
}

- (BOOL)performKeyEquivalent:(NSEvent *)e  // there is no Edit or File menu that would do it
{
    if ((e.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask & ~NSEventModifierFlagCapsLock) != NSEventModifierFlagCommand)
        return [super performKeyEquivalent:e];
    if (e.keyCode == kVK_ANSI_W) {
        [self.window performClose:nil];
        return YES;
    }
    if (e.keyCode == kVK_ANSI_V) {
        NSString *s = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
        if (s.length > 200) s = [s substringToIndex:200];
        s = [[s componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsJoinedByString:@" "];
        if (s.UTF8String) fr_ui_text(&g_ui, s.UTF8String);
        self.needsDisplay = YES;
        return YES;
    }
    return [super performKeyEquivalent:e];
}

- (void)keyDown:(NSEvent *)e
{
    int key = -1;
    switch (e.keyCode) {
    case kVK_Tab: key = e.modifierFlags & NSEventModifierFlagShift ? FR_KEY_BACKTAB : FR_KEY_TAB; break;
    case kVK_Return: case kVK_ANSI_KeypadEnter: key = FR_KEY_ENTER; break;
    case kVK_Space: key = FR_KEY_SPACE; break;
    case kVK_Escape: key = FR_KEY_ESC; break;
    case kVK_UpArrow: key = FR_KEY_UP; break;
    case kVK_DownArrow: key = FR_KEY_DOWN; break;
    case kVK_LeftArrow: key = FR_KEY_LEFT; break;
    case kVK_RightArrow: key = FR_KEY_RIGHT; break;
    case kVK_Delete: key = FR_KEY_BACKSPACE; break;
    }
    if (key >= 0) {
        if (fr_ui_key(&g_ui, key)) {
            [self.window performClose:nil];
            return;
        }
    } else if (!(e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) && e.characters.length) {
        unichar c = [e.characters characterAtIndex:0];
        if (c < 0xF700 || c > 0xF8FF) fr_ui_text(&g_ui, e.characters.UTF8String);  // not a function key
    }
    self.needsDisplay = YES;
}

- (void)stop
{
    [_timer invalidate];
    _timer = nil;
}

// VoiceOver reads the page: the switches and buttons are drawn, so they are described here.
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityGroupRole; }
- (NSString *)accessibilityLabel { return L(@"Настройки FastRevers. Те же переключатели есть в меню FastRevers.", @"FastRevers settings. The same switches are in the FastRevers menu."); }
@end

// exceptions.txt was changed (by an editor or by learning): the open window shows it.
static void SettingsReload(void)
{
    if (!g_uiOpen) return;
    fr_ui_reload(&g_ui);
    g_uiWindow.contentView.needsDisplay = YES;
}

static void ShowSettings(void)
{
    if (!g_uiOpen) {
        UiPrepare();
        g_uiLogin = LoginEnabled();
        fr_ui_open(&g_ui, &g_uiHost, FR_TAB_FIX, UiNow());
        g_uiOpen = YES;
        NSScreen *screen = NSScreen.mainScreen;
        double h = MIN((double)FR_UI_H, screen ? screen.visibleFrame.size.height - 30 : (double)FR_UI_H);
        g_uiWindow = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, FR_UI_W, h)
                                                 styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
                                                   backing:NSBackingStoreBuffered
                                                     defer:NO];
        g_uiWindow.releasedWhenClosed = NO;
        g_uiWindow.title = L(@"FastRevers — настройки", @"FastRevers settings");
        g_uiWindow.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        g_uiWindow.titlebarAppearsTransparent = YES;
        g_uiWindow.backgroundColor = Rgb(0x18181a);
        FRBoardView *v = [[FRBoardView alloc] initWithFrame:NSMakeRect(0, 0, FR_UI_W, h)];
        g_uiWindow.contentView = v;
        [g_uiWindow makeFirstResponder:v];
        [g_uiWindow center];
        __weak FRBoardView *view = v;  // a switch in the menu bar menu shows in the open window
        id changed = [NSNotificationCenter.defaultCenter addObserverForName:NSUserDefaultsDidChangeNotification
                                                                     object:nil
                                                                      queue:NSOperationQueue.mainQueue
                                                                 usingBlock:^(NSNotification *n) {
                                                                     (void)n;
                                                                     view.needsDisplay = YES;
                                                                 }];
        __block id seen = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowWillCloseNotification
                                                                          object:g_uiWindow
                                                                           queue:nil
                                                                      usingBlock:^(NSNotification *n) {
                                                                          (void)n;
                                                                          [(FRBoardView *)g_uiWindow.contentView stop];
                                                                          g_uiOpen = NO;
                                                                          fr_ui_close(&g_ui);
                                                                          [NSNotificationCenter.defaultCenter removeObserver:seen];
                                                                          [NSNotificationCenter.defaultCenter removeObserver:changed];
                                                                          seen = nil;
                                                                      }];
    }
    [NSApp activateIgnoringOtherApps:YES];
    [g_uiWindow makeKeyAndOrderFront:nil];
}

static char *SampleExceptions(size_t *n)
{
    static const char text[] = "nginx\nвпн\nkubectl\nгуглдок\n@Visual Studio Code\n";
    *n = sizeof text - 1;
    return strdup(text);
}

// FastRevers --render-settings <folder>: pictures of every page, for checks (nothing is read or saved).
static int RenderSettings(NSString *dir)
{
    int bad = 0;
    g_optTwoCaps = YES;
    g_uiLogin = 1;
    for (int lang = 0; lang < 2; lang++)
        for (int tab = 0; tab <= FR_TAB_COUNT; tab++) {  // the last picture: the board in motion
            g_ruUI = lang == 0;
            UiPrepare();
            g_uiHost.calm = 0;
            g_uiHost.exc_read = SampleExceptions;
            NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
                                                                            pixelsWide:FR_UI_W
                                                                            pixelsHigh:FR_UI_H
                                                                         bitsPerSample:8
                                                                       samplesPerPixel:4
                                                                              hasAlpha:YES
                                                                              isPlanar:NO
                                                                        colorSpaceName:NSDeviceRGBColorSpace
                                                                           bytesPerRow:0
                                                                          bitsPerPixel:0];
            NSGraphicsContext *c = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
            CGContextTranslateCTM(c.CGContext, 0, FR_UI_H);
            CGContextScaleCTM(c.CGContext, 1, -1);
            [NSGraphicsContext saveGraphicsState];
            NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c.CGContext flipped:YES];
            fr_ui_open(&g_ui, &g_uiHost, tab % FR_TAB_COUNT, 0);
            const double times[] = {0, 700, 910, tab == FR_TAB_COUNT ? 1100 : 3000};
            for (int i = 0; i < 4; i++) fr_ui_draw(&g_ui, &kUiDraw, FR_UI_W, FR_UI_H, times[i]);
            fr_ui_close(&g_ui);
            [NSGraphicsContext restoreGraphicsState];
            NSString *path = [dir stringByAppendingPathComponent:[NSString stringWithFormat:@"settings-%s-%d.png", lang ? "en" : "ru", tab]];
            if (![[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES]) bad++;
        }
    printf("settings pictures: %d failed\n", bad);
    return bad;
}

@interface LSDelegate : NSObject <NSApplicationDelegate, NSMenuDelegate>
@end

@implementation LSDelegate {
    NSStatusItem *_item;
    NSTimer *_trustTimer, *_excTimer, *_updTimer;
}

- (void)applicationDidFinishLaunching:(NSNotification *)note
{
    (void)note;
    NSString *bundleID = NSBundle.mainBundle.bundleIdentifier;
    pid_t me = NSProcessInfo.processInfo.processIdentifier, previous = 0;
    NSArray *args = NSProcessInfo.processInfo.arguments;
    NSUInteger au = [args indexOfObject:@"--after-update"];
    if (au != NSNotFound && au + 1 < args.count) previous = (pid_t)[args[au + 1] intValue];  // the copy that updated us
    for (NSRunningApplication *other in [NSRunningApplication runningApplicationsWithBundleIdentifier:bundleID ?: @""]) {
        if (other.processIdentifier == me) continue;
        if (previous && other.processIdentifier == previous) {
            for (int i = 0; i < 150 && !other.terminated; i++)
                [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
            continue;
        }
        if (!IsOldApp(other.bundleURL.lastPathComponent)) {
            [NSApp terminate:nil];  // already running
            return;
        }
        [other terminate];  // an older version (LiteSwitcher, LS): this copy takes over
        for (int i = 0; i < 50 && !other.terminated; i++)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
    }
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;  // same bundle id as the older versions: settings carry over
    [ud registerDefaults:@{@"auto" : @YES, @"doubleShift" : @YES, @"twoCapitals" : @YES}];
    g_optAuto = [ud boolForKey:@"auto"];
    g_optShift = [ud boolForKey:@"doubleShift"];
    g_optBackUndo = [ud boolForKey:@"backspaceUndo"];
    g_optTwoCaps = [ud boolForKey:@"twoCapitals"];
    g_optSound = [ud boolForKey:@"sound"];
    g_optRightCmd = [ud boolForKey:@"rightCommandSwitch"];

    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *support = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject;
    NSString *dir = [support stringByAppendingPathComponent:@"FastRevers"];
    for (NSString *oldName in @[ @"LiteSwitcher", @"LS" ]) {  // exceptions of the older versions, newest first
        NSString *oldDir = [support stringByAppendingPathComponent:oldName];
        if (![fm fileExistsAtPath:dir] && [fm fileExistsAtPath:oldDir]) [fm moveItemAtPath:oldDir toPath:dir error:nil];
    }
    g_excPath = [dir stringByAppendingPathComponent:@"exceptions.txt"];
    EnsureExceptionsFile();
    LoadExceptions();
    AdoptOldLogin();

    g_src = CGEventSourceCreate(kCGEventSourceStatePrivate);
    if (g_src) {
        CGEventSourceSetLocalEventsSuppressionInterval(g_src, 0);
        CGEventSourceSetLocalEventsFilterDuringSuppressionState(g_src, kCGEventFilterMaskPermitAllEvents,
                                                                kCGEventSuppressionStateSuppressionInterval);
    }

    _item = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
    _item.button.image = StatusImage();
    NSMenu *menu = [NSMenu new];
    menu.delegate = self;
    _item.menu = menu;

    [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceDidActivateApplicationNotification
                                                                object:nil
                                                                 queue:NSOperationQueue.mainQueue
                                                            usingBlock:^(NSNotification *n) {
                                                                (void)n;
                                                                ClearBuf();
                                                                UpdateFrontApp();
                                                            }];
    [NSDistributedNotificationCenter.defaultCenter
        addObserverForName:(__bridge NSString *)kTISNotifyEnabledKeyboardInputSourcesChanged
                    object:nil
                     queue:NSOperationQueue.mainQueue
                usingBlock:^(NSNotification *n) {
                    (void)n;
                    g_sources = nil;
                }];
    _excTimer = [NSTimer scheduledTimerWithTimeInterval:3
                                                repeats:YES
                                                  block:^(NSTimer *t) {
                                                      (void)t;
                                                      NSDate *d = ModDate(g_excPath);
                                                      if (d != g_excDate && ![d isEqualToDate:g_excDate]) LoadExceptions();
                                                  }];

    if (Translocated())
        ShowAlert(L(@"Перенесите FastRevers в «Программы»", @"Move FastRevers to Applications"), MoveToApplicationsText());
    [self warnAboutHammerspoon];
    id en, ru;
    FindLayouts(CurrentSource(), &en, &ru);
    if (!en || !ru)
        ShowAlert(L(@"FastRevers: нужны две раскладки", @"FastRevers needs two input sources"),
                  L(@"Добавьте в «Системные настройки → Клавиатура → Источники ввода» раскладку ABC (или США) и "
                    @"«Русская», «Украинская — ПК» или «Иврит».",
                    @"Add ABC (or U.S.) and Russian, Ukrainian (PC) or Hebrew in System Settings → Keyboard → Input Sources."));
    if (!Trusted(NO) && ![ud boolForKey:@"accessExplained"]) {  // once, before macOS asks for the access
        ShowAlert(L(@"Зачем FastRevers «Универсальный доступ»", @"Why FastRevers needs Accessibility access"),
                  L(@"Доступ нужен, чтобы видеть нажатия текущего слова и перепечатывать его. Нажатия не сохраняются "
                    @"и никуда не отправляются; на диск записываются только слова, исправление которых вы отменили.",
                    @"Access is needed to see the keys of the current word and retype it. Keystrokes are not saved or "
                    @"sent anywhere; only words whose fix you undid are written to disk."));
        [ud setBool:YES forKey:@"accessExplained"];
    }
    [self startWhenTrusted:YES];

    g_started = NSDate.date;
    if (previous)
        ShowAlert(L(@"FastRevers обновлён", @"FastRevers is updated"),
                  [NSString stringWithFormat:L(@"Установлена версия %s.", @"Version %s is installed."), LS_VERSION]);
    if (![ud objectForKey:@"updateCheck"]) AskUpdateConsent();  // once; nothing goes online before the answer
    _updTimer = [NSTimer scheduledTimerWithTimeInterval:120
                                                repeats:YES
                                                  block:^(NSTimer *t) {
                                                      (void)t;
                                                      UpdateTick();
                                                  }];
}

- (void)warnAboutHammerspoon
{
    if (![NSRunningApplication runningApplicationsWithBundleIdentifier:@"org.hammerspoon.Hammerspoon"].count) return;
    NSString *init = [NSString stringWithContentsOfFile:[NSHomeDirectory() stringByAppendingPathComponent:@".hammerspoon/init.lua"]
                                               encoding:NSUTF8StringEncoding
                                                  error:nil];
    if (![init containsString:@"require(\"LS\")"] && ![init containsString:@"require('LS')"]) return;
    ShowAlert(L(@"Старая версия LS работает в Hammerspoon", @"The old LS is running in Hammerspoon"),
              L(@"Иначе каждое слово будет исправляться дважды. Удалите строку require(\"LS\") из ~/.hammerspoon/init.lua "
                @"и выберите в Hammerspoon «Reload Config».",
                @"Otherwise every word is fixed twice. Remove the require(\"LS\") line from ~/.hammerspoon/init.lua "
                @"and choose Reload Config in Hammerspoon."));
}

- (void)startWhenTrusted:(BOOL)prompt
{
    if (Trusted(prompt) && StartTap()) {
        [_trustTimer invalidate];
        _trustTimer = nil;
        [self updateStatus];
        return;
    }
    [self updateStatus];
    if (!_trustTimer)
        _trustTimer = [NSTimer scheduledTimerWithTimeInterval:1.5
                                                      repeats:YES
                                                        block:^(NSTimer *t) {
                                                            (void)t;
                                                            [self startWhenTrusted:NO];
                                                        }];
}

- (void)updateStatus
{
    _item.button.appearsDisabled = g_tap == NULL;
    _item.button.toolTip = g_tap ? @"FastRevers " @LS_VERSION
                                 : L(@"FastRevers " @LS_VERSION @" ждёт доступа в «Универсальном доступе»", @"FastRevers " @LS_VERSION @" needs Accessibility access");
}

- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)flag
{
    (void)app;
    (void)flag;
    [_item.button performClick:nil];  // opened again from Finder: show the menu
    return NO;
}

- (NSMenuItem *)add:(NSMenu *)m title:(NSString *)title action:(SEL)action on:(BOOL)on
{
    NSMenuItem *i = [m addItemWithTitle:title action:action keyEquivalent:@""];
    i.target = self;
    i.state = on ? NSControlStateValueOn : NSControlStateValueOff;
    return i;
}

- (void)menuNeedsUpdate:(NSMenu *)m
{
    [m removeAllItems];
    NSMenuItem *about = [m addItemWithTitle:@"FastRevers " @LS_VERSION action:nil keyEquivalent:@""];  // installed version, always first
    about.enabled = NO;
    [m addItem:NSMenuItem.separatorItem];
    if (g_updLatest) {
        [self add:m title:[NSString stringWithFormat:L(@"Обновить до %@…", @"Update to %@…"), g_updLatest]
            action:@selector(installUpdate:) on:NO];
        [m addItem:NSMenuItem.separatorItem];
    }
    if (!g_tap) {
        [self add:m title:L(@"Разрешить доступ в «Универсальном доступе»…", @"Allow Accessibility access…")
            action:@selector(openAccessibility:) on:NO];
        [m addItem:NSMenuItem.separatorItem];
    }
    [self add:m title:L(@"Автопереключение", @"Auto-switching") action:@selector(toggleAuto:) on:g_optAuto];
    [self add:m title:L(@"Двойной Shift — исправить", @"Double Shift to fix") action:@selector(toggleShift:) on:g_optShift];
    [self add:m title:L(@"Настройки…", @"Settings…") action:@selector(openSettings:) on:NO];
    if (NSWorkspace.sharedWorkspace.voiceOverEnabled) {  // the drawn window says nothing to VoiceOver: the same switches here
        NSMenu *more = [NSMenu new];
        [self add:more title:L(@"Отменять исправление клавишей Delete", @"Delete right after a fix undoes it")
           action:@selector(toggleBackUndo:) on:g_optBackUndo];
        [self add:more title:L(@"Исправлять ДВе ЗАглавные в начале слова", @"Fix TWo CApitals at the start of a word")
           action:@selector(toggleTwoCaps:) on:g_optTwoCaps];
        [self add:more title:L(@"Звук при исправлении", @"Sound on every fix") action:@selector(toggleSound:) on:g_optSound];
        [self add:more title:L(@"Правый ⌘ — переключить раскладку", @"Right ⌘ switches the layout")
           action:@selector(toggleRightCmd:) on:g_optRightCmd];
        [m addItemWithTitle:L(@"Переключатели", @"Switches") action:nil keyEquivalent:@""].submenu = more;
    }
    [self add:m title:L(@"Запускать при входе в систему", @"Open at login") action:@selector(toggleLogin:) on:LoginEnabled()];
    [self add:m title:L(@"Исключения…", @"Exceptions…") action:@selector(openExceptions:) on:NO];
    [self add:m title:L(@"Перечитать исключения", @"Reload exceptions") action:@selector(reloadExceptions:) on:NO];
    [m addItem:NSMenuItem.separatorItem];
    [self add:m title:L(@"Проверять обновления", @"Check for updates") action:@selector(toggleUpdates:)
           on:[NSUserDefaults.standardUserDefaults boolForKey:@"updateCheck"]];
    if (!FromHomebrew()) {  // Homebrew updates FastRevers itself
        NSMenuItem *au = [self add:m title:L(@"Устанавливать обновления автоматически", @"Install updates automatically")
                            action:@selector(toggleAutoUpdate:)
                                on:[NSUserDefaults.standardUserDefaults boolForKey:@"updateCheck"] &&
                                   [NSUserDefaults.standardUserDefaults boolForKey:@"updateAuto"]];
        if (![NSUserDefaults.standardUserDefaults boolForKey:@"updateCheck"]) au.action = nil;  // greyed out
    }
    [self add:m title:L(@"Проверить сейчас", @"Check now") action:@selector(checkNow:) on:NO];
    [m addItem:NSMenuItem.separatorItem];
    [self add:m title:L(@"Конфиденциальность…", @"Privacy…") action:@selector(openPrivacy:) on:NO];
    [self add:m title:L(@"Поддержать проект…", @"Support the project…") action:@selector(openDonate:) on:NO];
    NSMenuItem *quit = [m addItemWithTitle:L(@"Выйти из FastRevers", @"Quit FastRevers") action:@selector(terminate:) keyEquivalent:@"q"];
    quit.target = NSApp;
}

- (void)toggleAuto:(id)sender
{
    (void)sender;
    g_optAuto = !g_optAuto;
    [NSUserDefaults.standardUserDefaults setBool:g_optAuto forKey:@"auto"];
}

- (void)toggleUpdates:(id)sender
{
    (void)sender;
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    [ud setBool:![ud boolForKey:@"updateCheck"] forKey:@"updateCheck"];
}

- (void)toggleAutoUpdate:(id)sender
{
    (void)sender;
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    [ud setBool:![ud boolForKey:@"updateAuto"] forKey:@"updateAuto"];
}

- (void)checkNow:(id)sender
{
    (void)sender;
    CheckForUpdate(YES);
}

- (void)installUpdate:(id)sender
{
    (void)sender;
    g_updPending = g_updQuiet = NO;
    InstallUpdate();
}

- (void)toggleBackUndo:(id)sender
{
    (void)sender;
    g_optBackUndo = !g_optBackUndo;
    [NSUserDefaults.standardUserDefaults setBool:g_optBackUndo forKey:@"backspaceUndo"];
}

- (void)toggleTwoCaps:(id)sender
{
    (void)sender;
    g_optTwoCaps = !g_optTwoCaps;
    [NSUserDefaults.standardUserDefaults setBool:g_optTwoCaps forKey:@"twoCapitals"];
}

- (void)toggleSound:(id)sender
{
    (void)sender;
    g_optSound = !g_optSound;
    [NSUserDefaults.standardUserDefaults setBool:g_optSound forKey:@"sound"];
}

- (void)toggleRightCmd:(id)sender
{
    (void)sender;
    g_optRightCmd = !g_optRightCmd;
    [NSUserDefaults.standardUserDefaults setBool:g_optRightCmd forKey:@"rightCommandSwitch"];
}

- (void)openSettings:(id)sender
{
    (void)sender;
    ShowSettings();
}

- (void)toggleShift:(id)sender
{
    (void)sender;
    g_optShift = !g_optShift;
    [NSUserDefaults.standardUserDefaults setBool:g_optShift forKey:@"doubleShift"];
}

- (void)toggleLogin:(id)sender
{
    (void)sender;
    SetLogin(!LoginEnabled());
    g_uiLogin = LoginEnabled();
    SettingsReload();
}

- (void)openExceptions:(id)sender
{
    (void)sender;
    EnsureExceptionsFile();
    [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:g_excPath]];
}

- (void)reloadExceptions:(id)sender
{
    (void)sender;
    LoadExceptions();
}

- (void)openDonate:(id)sender
{
    (void)sender;
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@LS_DONATE_URL]];
}

- (void)openPrivacy:(id)sender
{
    (void)sender;
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@LS_PRIVACY_URL]];
}

- (void)openAccessibility:(id)sender
{
    (void)sender;
    Trusted(YES);
    [NSWorkspace.sharedWorkspace
        openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"]];
}

@end

// ------------------------------------------------------------------ checks run in CI: FastRevers --selftest, FastRevers --render-icon out.png
static id InstalledSource(NSString *sid)
{
    NSDictionary *f = @{(__bridge NSString *)kTISPropertyInputSourceID : sid};
    NSArray *a = CFBridgingRelease(TISCreateInputSourceList((__bridge CFDictionaryRef)f, true));
    return a.firstObject;
}

static int KeysFor(NSString *text, id source, LSKey *out)
{
    int n = 0;
    for (NSUInteger i = 0; i < text.length && n < kMaxKeys; i++) {
        unichar c = [text characterAtIndex:i];
        if (c == ' ') {
            out[n++] = (LSKey){kSpaceMark, false, false};
            continue;
        }
        BOOL found = NO;
        for (int shift = 0; shift < 2 && !found; shift++)
            for (CGKeyCode k = 0; k <= 50 && !found; k++) {
                if (!IsCharKey(k)) continue;
                LSKey key = {k, shift != 0, false};
                NSString *s = Render(&key, 1, source);
                if (s.length == 1 && [s characterAtIndex:0] == c) {
                    out[n++] = key;
                    found = YES;
                }
            }
        if (!found) return -1;
    }
    return n;
}

static int SelfTest(void)
{
    static char report[16384];
    int fails = ls_selftest(report, (int)sizeof report);
    printf("== detector ==\n%s== layouts ==\n", report);
    id us = InstalledSource(@"com.apple.keylayout.US") ?: InstalledSource(@"com.apple.keylayout.ABC");
    if (!us || SourceLang(us) != LangEn) {
        printf("FAIL no U.S./ABC layout\n");
        return fails + 1;
    }
    for (NSString *rid in @[ @"com.apple.keylayout.RussianWin", @"com.apple.keylayout.Russian",
                             @"com.apple.keylayout.Ukrainian-PC", @"com.apple.keylayout.Hebrew" ]) {
        id ru = InstalledSource(rid);
        BOOL uk = [rid containsString:@"Ukrainian"], he = [rid containsString:@"Hebrew"];
        if (!ru || SourceLang(ru) != (he ? LangHe : uk ? LangUk : LangRu)) {
            printf("FAIL %s: not found\n", rid.UTF8String);
            fails++;
            continue;
        }
        BOOL pc = [rid hasSuffix:@"Win"] || [rid hasSuffix:@"-PC"];
        struct {
            __unsafe_unretained NSString *typed;
            BOOL inEn;
            __unsafe_unretained NSString *expect;
            int fix;   // expected auto-fix decision, -1 = not checked
            BOOL pcOnly;
        } ruCases[] = {
            {@"ghbdtn", YES, @"привет", 1, NO},     {@"cgfcb,j", YES, @"спасибо", 1, NO},
            {@"[jhjij", YES, @"хорошо", 1, NO},     {@"hello", YES, @"руддщ", 0, NO},
            {@"руддщ", NO, @"hello", 1, NO},        {@"привет", NO, @"ghbdtn", 0, NO},
            {@"Ghbdtn? vbh!", YES, @"Привет, мир!", -1, YES},
            {@"Руддщб цщкдв", NO, @"Hello, world", -1, YES},
        }, ukCases[] = {
            {@"ghbdsn", YES, @"привіт", 1, NO},     {@"lzre.", YES, @"дякую", 1, NO},
            {@"rhf]yf", YES, @"країна", 1, NO},     {@"hello", YES, @"руддщ", 0, NO},
            {@"руддщ", NO, @"hello", 1, NO},        {@"сьогодні", NO, @"cmjujlys", 0, NO},
            {@"їжак", NO, @"];fr", 0, NO},
            {@"Ghbdsn? cdsn!", YES, @"Привіт, світ!", -1, YES},
        }, heCases[] = {
            {@"akuo", YES, @"שלום", 1, NO},         {@"njac", YES, @"מחשב", 1, NO},
            {@"hello", YES, @"יקךךם", 0, NO},       {@"יקךךם", NO, @"hello", 1, NO},
            {@"שלום", NO, @"akuo", 0, NO},
        };
        __typeof__(&ruCases[0]) cases = he ? heCases : uk ? ukCases : ruCases;
        size_t count = he ? sizeof heCases / sizeof heCases[0]
                     : uk ? sizeof ukCases / sizeof ukCases[0] : sizeof ruCases / sizeof ruCases[0];
        for (size_t i = 0; i < count; i++) {
            if (cases[i].pcOnly && !pc) continue;
            LSKey keys[kMaxKeys];
            id src = cases[i].inEn ? us : ru, other = cases[i].inEn ? ru : us;
            int n = KeysFor(cases[i].typed, src, keys);
            NSString *same = n < 0 ? @"?" : Render(keys, n, src), *conv = n < 0 ? @"?" : Render(keys, n, other);
            NSString *mapped = MapText(cases[i].typed, us, ru, cases[i].inEn);
            BOOL ok = [same isEqualToString:cases[i].typed] && [conv isEqualToString:cases[i].expect] &&
                      [mapped isEqualToString:cases[i].expect];
            int fix = -1;
            if (cases[i].fix >= 0) {
                fix = ShouldSwitch(cases[i].inEn ? same : conv, cases[i].inEn ? conv : same, cases[i].inEn,
                                   SourceLang(ru));
                ok = ok && fix == cases[i].fix;
            }
            if (!ok) fails++;
            printf("%s %-9s %s -> keys %s, text %s%s\n", ok ? "ok  " : "FAIL", he ? "Hebrew" : uk ? "UK-PC" : pc ? "PC" : "Mac",
                   cases[i].typed.UTF8String,
                   conv.UTF8String, mapped.UTF8String, fix < 0 ? "" : fix ? ", switch" : ", keep");
        }
    }
    printf("%d failed\n", fails);
    return fails;
}

static int RenderIcon(NSString *path)
{
    NSImage *img = StatusImage();
    const CGFloat k = 8, w = 22 * k, h = 16 * k, pad = 6 * k;
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
                                                                    pixelsWide:(NSInteger)(2 * w + 3 * pad)
                                                                    pixelsHigh:(NSInteger)(h + 2 * pad)
                                                                 bitsPerSample:8
                                                               samplesPerPixel:4
                                                                      hasAlpha:YES
                                                                      isPlanar:NO
                                                                colorSpaceName:NSDeviceRGBColorSpace
                                                                   bytesPerRow:0
                                                                  bitsPerPixel:0];
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
    [[NSColor colorWithWhite:0.92 alpha:1] setFill];
    NSRectFill(NSMakeRect(0, 0, w + 1.5 * pad, h + 2 * pad));
    [[NSColor colorWithWhite:0.16 alpha:1] setFill];
    NSRectFill(NSMakeRect(w + 1.5 * pad, 0, w + 1.5 * pad, h + 2 * pad));
    [img drawInRect:NSMakeRect(pad, pad, w, h)];  // light menu bar: black
    NSImage *white = [NSImage imageWithSize:img.size
                                    flipped:NO
                             drawingHandler:^BOOL(NSRect r) {
                                 [img drawInRect:r];
                                 [NSColor.whiteColor set];
                                 NSRectFillUsingOperation(r, NSCompositingOperationSourceAtop);
                                 return YES;
                             }];
    [white drawInRect:NSMakeRect(w + 2 * pad, pad, w, h)];  // dark menu bar: white
    [NSGraphicsContext restoreGraphicsState];
    NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    return [png writeToFile:path atomically:YES] ? 0 : 1;
}

static LSDelegate *g_delegate;

int main(int argc, const char *argv[])
{
    @autoreleasepool {
        for (NSString *lang in NSLocale.preferredLanguages)
            if ([lang hasPrefix:@"ru"]) g_ruUI = YES;
        if (argc >= 2 && strcmp(argv[1], "--selftest") == 0) return SelfTest();
        if (argc >= 3 && strcmp(argv[1], "--render-icon") == 0) return RenderIcon(@(argv[2]));
        if (argc >= 3 && strcmp(argv[1], "--render-settings") == 0) return RenderSettings(@(argv[2]));
        NSApplication *app = NSApplication.sharedApplication;
        g_delegate = [LSDelegate new];
        app.delegate = g_delegate;
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [app run];
    }
    return 0;
}
