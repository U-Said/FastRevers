// FastRevers for Windows: fixes text typed in the wrong RU/EN keyboard layout.
// One native .exe: no installer, no runtime, settings are kept next to the exe. The same exe also runs
// from the Microsoft Store package (MSIX): then settings live in the package's data folder.
//   Space                  - a word typed in the wrong layout is fixed automatically
//   Pause or double Shift  - fix the last word (again - revert); with no fresh word, fix the selected text
//   Shift+Pause            - fix the selected text
#include <windows.h>
#include <appmodel.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <roapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windows.applicationmodel.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <deque>
#include <string>
#include <vector>

#include "fr_ui.h"
#include "fr_verify.h"
#include "ls_core.h"
#include "resource.h"
#include "update.h"

namespace {

constexpr ULONG_PTR kMagic = 0x4C53;   // marks our own SendInput events so the hook skips them
constexpr DWORD kTapMaxHold = 400;     // ms: a longer Shift press is not a tap
constexpr DWORD kDoubleTapGap = 400;   // ms between the two taps of a double Shift
constexpr WORD kLangEn = LANG_ENGLISH, kLangRu = LANG_RUSSIAN, kLangUk = LANG_UKRAINIAN, kLangHe = LANG_HEBREW;
#ifndef LS_TEST_UPDATE
const wchar_t kWndClass[] = L"LS_LiteSwitcher";        // the same in every version since 2.0: one copy of any
const wchar_t kMutex[] = L"Local\\LS_LiteSwitcher";     // of them runs, and an older one is found and closed
#else  // local update test build (/DLS_TEST_UPDATE): runs next to the real FastRevers, with no keyboard hook
const wchar_t kWndClass[] = L"FR_UpdateTest";
const wchar_t kMutex[] = L"Local\\FR_UpdateTest";
#endif
const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t kApprovedKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
#ifndef LS_TEST_UPDATE
const wchar_t kRunName[] = L"FastRevers";
#else
const wchar_t kRunName[] = L"FastRevers-Test";  // the test build never touches the real program's start with Windows
#endif
const wchar_t kStartupTaskId[] = L"FastReversStartup";  // windows.startupTask in windows/msix/AppxManifest.xml

// Earlier names of the program, newest first: 2.1.x was LiteSwitcher, 2.0.x was LS. Their settings and
// autostart are taken over once; when both are there, the newer one wins.
struct OldName {
    const wchar_t *exe, *ini, *dir, *run;
};
const OldName kOldNames[] = {
    {L"LiteSwitcher.exe", L"LiteSwitcher.ini", L"LiteSwitcher", L"LiteSwitcher"},
    {L"LS.exe", L"LS.ini", L"LS", L"LS"},
};
const char kTerminals[] =
    "windowsterminal cmd powershell pwsh conhost openconsole putty kitty mintty alacritty wezterm-gui mobaxterm tabby hyper";

enum : UINT { WM_TRAY = WM_APP + 1, WM_LS_RUN, WM_LS_HELLO, WM_LS_CHECKED, WM_LS_DOWNLOADED };
enum : UINT { IDM_AUTO = 100, IDM_SHIFT, IDM_STARTUP, IDM_EXCEPTIONS, IDM_RELOAD, IDM_EXIT, IDM_DONATE, IDM_PRIVACY,
              IDM_UPD_CHECK, IDM_UPD_NOW, IDM_UPD_INSTALL, IDM_UPD_AUTO, IDM_SETTINGS };
constexpr UINT_PTR kTimerExceptions = 1, kTimerUpdate = 2, kTimerConsent = 3;
constexpr long long kUpdateEvery = 12 * 3600;  // seconds between checks (the owner's rule: at least every 12 h)
constexpr ULONGLONG kUpdateNotBefore = 2 * 60 * 1000;  // ms after start: the check never runs at startup

struct Key {
    WORD vk, sc;
    bool shift, caps;
};

// A key the user pressed while a fix was waiting to be typed: held back and typed right after it.
struct LateKey {
    WORD vk, sc;
    bool ext, shift, ctrl, alt;
};

// Work decided inside the keyboard hook and carried out right after it returns.
struct Action {
    int selection;       // work on the selected text instead of retyping: one of the Sel values below
    int erase;           // characters to delete
    std::wstring text;   // text to type instead
    WORD tail;           // key to send afterwards (the Space that triggered the fix), 0 for none
    HWND target;         // window whose layout is switched
    HKL hkl;             // layout to switch to
    std::wstring learn;  // word to add to the exceptions (an auto-fix was undone)
    std::vector<LateKey> late;  // typed by the user before this fix was sent
};

HINSTANCE g_inst;
HWND g_wnd;
HHOOK g_kbd, g_mouse;
UINT g_taskbarCreated;
bool g_ru;        // Russian UI
bool g_packaged;  // runs from the Microsoft Store package (MSIX)
bool g_closedOld, g_adoptedFiles, g_adoptedStartup;  // what was taken over from an older version at this start
const wchar_t *g_oldExe;                             // and the file name of that version
std::wstring g_exe, g_dir, g_ini, g_exc;
bool g_optAuto = true, g_optShift = true;
bool g_optBackUndo = false;  // Backspace right after an auto-fix brings the word back
bool g_optTwoCaps = true;    // "HEllo" -> "Hello" after Space
bool g_optSound = false;     // a short sound on every fix

// What a hotkey does with the selected text (Action::selection).
enum Sel { SEL_NONE, SEL_LAYOUT, SEL_CASE, SEL_TRANSLIT };
// Hotkeys: virtual key + modifiers (HOTKEYF_SHIFT 1, HOTKEYF_CONTROL 2, HOTKEYF_ALT 4), as the hotkey control gives
// them; 0 = none. Kept in FastRevers.ini, [Keys], as mods * 256 + vk.
enum Hk { HK_WORD, HK_SEL, HK_CASE, HK_TRANSLIT, HK_COUNT };
const wchar_t *const kHkNames[HK_COUNT] = {L"FixWord", L"FixSelection", L"ChangeCase", L"Translit"};
const WORD kHkDefaults[HK_COUNT] = {VK_PAUSE, (HOTKEYF_SHIFT << 8) | VK_PAUSE, (HOTKEYF_ALT << 8) | VK_PAUSE, 0};
WORD g_hk[HK_COUNT];
// A key that switches the layout by a single press (in addition to the Windows shortcut).
enum SwitchKey { SWK_NONE, SWK_CAPS, SWK_RCTRL, SWK_COUNT };
int g_switchKey = SWK_NONE;
HWND g_settingsWnd = nullptr;  // while it is in front, the hook leaves all keys alone (hotkeys are being set)
bool g_settingsPlain = false;  // it is the plain one, with standard controls
bool g_rctrlDown = false, g_rctrlClean = false;
DWORD g_rctrlDownAt = 0;
FILETIME g_excTime{};
NOTIFYICONDATAW g_nid{};

std::vector<Key> g_buf;          // keys of the current word
HKL g_bufHkl = 0;                // layout the word is being typed in
HKL g_bufLayout = 0;             // layout the word is shown in after our own fix
std::wstring g_lastAuto;         // the word as it was before the last auto-fix (learning on undo)
HWND g_lastFg = 0;
bool g_fgExcluded = false;
bool g_fgRemote = false;  // a remote desktop window: the keys belong to the other computer
bool g_caps = false, g_capsDown = false;
bool g_shiftDown[2]{};
bool g_shiftClean = false;
DWORD g_shiftDownAt = 0, g_lastTap = 0;
std::deque<Action> g_actions;
bool g_selBusy = false;

const wchar_t *T(const wchar_t *ru, const wchar_t *en) { return g_ru ? ru : en; }

bool DetectRussianUi()
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN ||
           PRIMARYLANGID(LANGIDFROMLCID(GetUserDefaultLCID())) == LANG_RUSSIAN;
}

// ------------------------------------------------------------------ files and settings
std::string Utf8(const std::wstring &w)
{
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

bool ReadAll(const std::wstring &path, std::string &out)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart < (16 << 20);
    if (ok) {
        out.resize((size_t)size.QuadPart);
        DWORD got = 0;
        ok = out.empty() || (ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size());
    }
    CloseHandle(h);
    return ok;
}

bool Append(const std::wstring &path, const std::string &data)
{
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = WriteFile(h, data.data(), (DWORD)data.size(), &put, nullptr) && put == data.size();
    CloseHandle(h);
    return ok;
}

FILETIME FileTime(const std::wstring &path)
{
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) return d.ftLastWriteTime;
    return {};
}

bool Exists(const std::wstring &path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// Settings of an older name (LiteSwitcher.ini, LS.ini, %APPDATA%\LiteSwitcher...) are taken over once, by
// renaming them.
bool AdoptOld(const std::wstring &oldPath, const std::wstring &newPath, const wchar_t *oldExe)
{
    if (Exists(newPath) || !Exists(oldPath) || !MoveFileW(oldPath.c_str(), newPath.c_str())) return false;
    g_adoptedFiles = true;
    if (!g_oldExe) g_oldExe = oldExe;
    return true;
}

void AdoptOldIni(const std::wstring &dir)
{
    for (const OldName &o : kOldNames) AdoptOld(dir + L"\\" + o.ini, dir + L"\\FastRevers.ini", o.exe);
}

bool IsPackaged()
{
    UINT32 n = 0;
    return GetCurrentPackageFullName(&n, nullptr) == ERROR_INSUFFICIENT_BUFFER;
}

// The package's own data folder, %LOCALAPPDATA%\Packages\<family>\LocalState. It is a real folder, so
// Notepad (outside the package) opens exceptions.txt there; plain AppData writes of a packaged app would
// be redirected into a private copy that Notepad does not see.
std::wstring PackageDataDir()
{
    UINT32 n = 0;
    if (GetCurrentPackageFamilyName(&n, nullptr) != ERROR_INSUFFICIENT_BUFFER || !n) return {};
    std::wstring family(n, L'\0');
    if (GetCurrentPackageFamilyName(&n, family.data()) != ERROR_SUCCESS) return {};
    family.resize(wcslen(family.c_str()));
    std::wstring dir;
    PWSTR local = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)))
        dir = std::wstring(local) + L"\\Packages\\" + family + L"\\LocalState";
    CoTaskMemFree(local);
    return dir;
}

void InitPaths()
{
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, ARRAYSIZE(buf));
    g_exe.assign(buf, n);
    g_dir = g_exe.substr(0, g_exe.find_last_of(L"\\/"));
    g_packaged = IsPackaged();
    std::wstring packageDir = g_packaged ? PackageDataDir() : std::wstring();
    if (!packageDir.empty()) {  // Microsoft Store: the program folder is read-only
        g_dir = packageDir;
        CreateDirectoryW(g_dir.c_str(), nullptr);
        g_ini = g_dir + L"\\FastRevers.ini";
        g_exc = g_dir + L"\\exceptions.txt";
        return;
    }
    // Portable: settings live next to FastRevers.exe. If that folder is read-only, fall back to
    // %APPDATA%\FastRevers.
    AdoptOldIni(g_dir);
    HANDLE h = CreateFileW((g_dir + L"\\FastRevers.ini").c_str(), FILE_APPEND_DATA,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
    } else {
        PWSTR app = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &app))) {
            std::wstring base(app);
            for (const OldName &o : kOldNames) AdoptOld(base + L"\\" + o.dir, base + L"\\FastRevers", o.exe);
            g_dir = base + L"\\FastRevers";
            CreateDirectoryW(g_dir.c_str(), nullptr);
            AdoptOldIni(g_dir);
        }
        CoTaskMemFree(app);
    }
    g_ini = g_dir + L"\\FastRevers.ini";
    g_exc = g_dir + L"\\exceptions.txt";
}

bool ReadOption(const wchar_t *name, int def)
{
    return GetPrivateProfileIntW(L"Options", name, def, g_ini.c_str()) != 0;
}

void WriteOption(const wchar_t *name, bool value)
{
    WritePrivateProfileStringW(L"Options", name, value ? L"1" : L"0", g_ini.c_str());
}

void LoadKeyOptions()
{
    for (int i = 0; i < HK_COUNT; i++)
        g_hk[i] = (WORD)GetPrivateProfileIntW(L"Keys", kHkNames[i], kHkDefaults[i], g_ini.c_str());
    g_switchKey = (int)GetPrivateProfileIntW(L"Keys", L"SwitchLayout", SWK_NONE, g_ini.c_str());
    if (g_switchKey < 0 || g_switchKey >= SWK_COUNT) g_switchKey = SWK_NONE;
    g_optBackUndo = ReadOption(L"BackspaceUndo", 0);
    g_optTwoCaps = ReadOption(L"TwoCapitals", 1);
    g_optSound = ReadOption(L"Sound", 0);
}

void SaveKeyOptions()
{
    for (int i = 0; i < HK_COUNT; i++)
        WritePrivateProfileStringW(L"Keys", kHkNames[i], std::to_wstring(g_hk[i]).c_str(), g_ini.c_str());
    WritePrivateProfileStringW(L"Keys", L"SwitchLayout", std::to_wstring(g_switchKey).c_str(), g_ini.c_str());
    WriteOption(L"Auto", g_optAuto);
    WriteOption(L"DoubleShift", g_optShift);
    WriteOption(L"BackspaceUndo", g_optBackUndo);
    WriteOption(L"TwoCapitals", g_optTwoCaps);
    WriteOption(L"Sound", g_optSound);
}

// ------------------------------------------------------------------ exceptions
void SettingsReload();

void LoadExceptions()
{
    ls_exc_reset();
    std::string t = kTerminals;
    for (size_t i = 0; i < t.size();) {
        size_t j = t.find(' ', i);
        if (j == std::string::npos) j = t.size();
        ls_app_add_utf8(t.substr(i, j - i).c_str());
        i = j + 1;
    }
    std::string data;
    if (ReadAll(g_exc, data)) ls_exc_load(data.data(), data.size());
    g_excTime = FileTime(g_exc);
    g_lastFg = nullptr;  // check the active program against the new list
    SettingsReload();
}

void EnsureExceptionsFile()
{
    if (Exists(g_exc)) return;
    Append(g_exc, Utf8(T(L"# Исключения FastRevers. Одно слово в строке — оно не будет автоисправляться.\r\n"
                         L"# Строка вида @имя_программы (без .exe) отключает автопереключение в этой программе.\r\n",
                         L"# FastRevers exceptions. One word per line: it will not be auto-fixed.\r\n"
                         L"# A line like @program_name (without .exe) turns auto-switching off in that program.\r\n")));
}

void AddException(const std::wstring &word)
{
    const ls_char *w = (const ls_char *)word.data();
    if (word.empty() || ls_exc_has_word(w, (int)word.size())) return;
    ls_exc_add_word(w, (int)word.size());
    EnsureExceptionsFile();
    std::string data, line = Utf8(word) + "\r\n";
    if (ReadAll(g_exc, data) && !data.empty() && data.back() != '\n') line = "\r\n" + line;
    Append(g_exc, line);
    g_excTime = FileTime(g_exc);
    SettingsReload();
}

// ------------------------------------------------------------------ layouts
WORD Lang(HKL h) { return PRIMARYLANGID(LOWORD((UINT_PTR)h)); }

int LayoutList(HKL *list, int cap) { return GetKeyboardLayoutList(cap, list); }

// The languages paired with English: Russian, Ukrainian and Hebrew.
bool IsOther(HKL h) { return h && (Lang(h) == kLangRu || Lang(h) == kLangUk || Lang(h) == kLangHe); }
int CoreLang(HKL h) { return Lang(h) == kLangUk ? LS_LANG_UK : Lang(h) == kLangHe ? LS_LANG_HE : LS_LANG_RU; }

HKL g_lastOther = 0;  // the Russian, Ukrainian or Hebrew layout used last: it is the pair for English

// The English layout and the other one of the pair (Russian, Ukrainian or Hebrew). The active layout is preferred; with
// English active, the other one is the one used last, else the first in the Windows list.
void FindLayouts(HKL cur, HKL *en, HKL *ru)
{
    HKL list[64];
    int n = LayoutList(list, 64);
    *en = *ru = nullptr;
    bool lastFound = false;
    for (int i = 0; i < n; i++) {
        if (Lang(list[i]) == kLangEn && !*en) *en = list[i];
        if (IsOther(list[i]) && !*ru) *ru = list[i];
        if (list[i] == g_lastOther) lastFound = true;
    }
    if (lastFound) *ru = g_lastOther;
    if (cur && Lang(cur) == kLangEn) *en = cur;
    if (IsOther(cur)) *ru = g_lastOther = cur;
}

HKL NextLayout(HKL cur)
{
    HKL en, ru;
    FindLayouts(cur, &en, &ru);
    if (en && ru) return IsOther(cur) ? en : ru;
    HKL list[64];
    int n = LayoutList(list, 64);
    if (n < 2) return cur;
    for (int i = 0; i < n; i++)
        if (list[i] == cur) return list[(i + 1) % n];
    return list[0];
}

// Layout of the window that has keyboard focus; target receives the focus window.
HKL FocusLayout(HWND *target)
{
    HWND fg = GetForegroundWindow(), w = fg;
    if (target) *target = fg;
    if (!fg) return nullptr;
    DWORD tid = GetWindowThreadProcessId(fg, nullptr);
    GUITHREADINFO gti{sizeof(gti)};
    if (GetGUIThreadInfo(tid, &gti) && gti.hwndFocus) {
        w = gti.hwndFocus;
        tid = GetWindowThreadProcessId(w, nullptr);
    }
    if (target) *target = w;
    return GetKeyboardLayout(tid);
}

void SwitchLayout(HWND target, HKL hkl)
{
    if (target && hkl) PostMessageW(target, WM_INPUTLANGCHANGEREQUEST, 0, (LPARAM)hkl);
}

// Text the keys give in a layout. Keys are matched by scan code, so it also works with Dvorak and the like.
std::wstring Render(const std::vector<Key> &keys, HKL hkl)
{
    BYTE state[256]{};
    wchar_t out[8];
    std::wstring s;
    for (const Key &k : keys) {
        if (k.vk == VK_SPACE) {
            s += L' ';
            continue;
        }
        state[VK_SHIFT] = k.shift ? 0x80 : 0;
        state[VK_CAPITAL] = k.caps ? 1 : 0;
        UINT vk = k.sc ? MapVirtualKeyExW(k.sc, MAPVK_VSC_TO_VK, hkl) : 0;
        if (!vk) vk = k.vk;
        int n = ToUnicodeEx(vk, k.sc, state, out, 8, 4 /* keep the keyboard state */, hkl);
        if (n > 0) s.append(out, n);
    }
    return s;
}

// The two layouts key by key, for converting selected text.
void BuildMap(HKL en, HKL ru, std::wstring &enChars, std::wstring &ruChars)
{
    static const WORD scans[] = {0x29, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D,
                                 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x2B,
                                 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28,
                                 0x2C, 0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x56};
    BYTE state[256]{};
    enChars.clear();
    ruChars.clear();
    for (int shift = 0; shift < 2; shift++) {
        state[VK_SHIFT] = shift ? 0x80 : 0;
        for (WORD sc : scans) {
            UINT ve = MapVirtualKeyExW(sc, MAPVK_VSC_TO_VK, en), vr = MapVirtualKeyExW(sc, MAPVK_VSC_TO_VK, ru);
            wchar_t a[8], b[8];
            if (!ve || !vr) continue;
            if (ToUnicodeEx(ve, sc, state, a, 8, 4, en) == 1 && ToUnicodeEx(vr, sc, state, b, 8, 4, ru) == 1 &&
                a[0] != b[0]) {
                enChars += a[0];
                ruChars += b[0];
            }
        }
    }
}

std::wstring MapText(std::wstring s, HKL en, HKL ru, bool toRu)
{
    std::wstring e, r;
    BuildMap(en, ru, e, r);
    const std::wstring &from = toRu ? e : r, &to = toRu ? r : e;
    ls_map_text((ls_char *)s.data(), (int)s.size(), (const ls_char *)from.data(), (const ls_char *)to.data(),
                (int)from.size());
    return s;
}

// ------------------------------------------------------------------ the active program
// File name of the window's program without ".exe".
std::wstring ProgramName(HWND fg)
{
    if (!fg) return {};
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return {};
    wchar_t path[MAX_PATH * 2];
    DWORD n = ARRAYSIZE(path);
    BOOL ok = QueryFullProcessImageNameW(h, 0, path, &n);
    CloseHandle(h);
    if (!ok) return {};
    std::wstring name(path, n);
    name.erase(0, name.find_last_of(L'\\') + 1);
    if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0) name.resize(name.size() - 4);
    return name;
}

// In a RustDesk window the words are fixed by FastRevers on the remote computer. Two copies answering the same
// double Shift erase the word: RustDesk passes our Backspaces on, but not the letters typed as text.
bool IsRemoteViewer(const std::wstring &name) { return _wcsicmp(name.c_str(), L"rustdesk") == 0; }

// Classic password boxes (Win32 and WinForms edits); other programs are not detectable cheaply.
bool IsPasswordBox(HWND w)
{
    wchar_t cls[64];
    if (!w || !GetClassNameW(w, cls, ARRAYSIZE(cls))) return false;
    CharUpperW(cls);
    if (wcscmp(cls, L"EDIT") != 0 && !wcsstr(cls, L".EDIT.")) return false;
    return (GetWindowLongPtrW(w, GWL_STYLE) & ES_PASSWORD) != 0;
}

// ------------------------------------------------------------------ synthetic input
void AddKey(std::vector<INPUT> &in, WORD vk, WORD sc, DWORD flags)
{
    INPUT i{};
    i.type = INPUT_KEYBOARD;
    i.ki.wVk = vk;
    i.ki.wScan = sc;
    i.ki.dwFlags = flags;
    i.ki.dwExtraInfo = kMagic;
    in.push_back(i);
}

struct ModKey {
    WORD vk, sc;
    DWORD ext;
};
const ModKey kCtrlAltWin[] = {{VK_LCONTROL, 0x1D, 0},  {VK_RCONTROL, 0x1D, KEYEVENTF_EXTENDEDKEY},
                              {VK_LMENU, 0x38, 0},     {VK_RMENU, 0x38, KEYEVENTF_EXTENDEDKEY},
                              {VK_LWIN, 0x5B, KEYEVENTF_EXTENDEDKEY}, {VK_RWIN, 0x5C, KEYEVENTF_EXTENDEDKEY}};

// The keys pressed while the fix was waiting, with the modifiers they were pressed with.
void AddLate(std::vector<INPUT> &in, const std::vector<LateKey> &late)
{
    bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0, ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0,
         alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    for (const LateKey &k : late) {
        bool addCtrl = k.ctrl && !ctrl, addAlt = k.alt && !alt, addShift = k.shift && !shift;
        if (addCtrl) AddKey(in, VK_LCONTROL, 0x1D, 0);
        if (addAlt) AddKey(in, VK_LMENU, 0x38, 0);
        if (addShift) AddKey(in, VK_LSHIFT, 0x2A, 0);
        DWORD ext = k.ext ? KEYEVENTF_EXTENDEDKEY : 0;
        AddKey(in, k.vk, k.sc, ext);
        AddKey(in, k.vk, k.sc, ext | KEYEVENTF_KEYUP);
        if (addShift) AddKey(in, VK_LSHIFT, 0x2A, KEYEVENTF_KEYUP);
        if (addAlt) AddKey(in, VK_LMENU, 0x38, KEYEVENTF_KEYUP);
        if (addCtrl) AddKey(in, VK_LCONTROL, 0x1D, KEYEVENTF_KEYUP);
    }
}

void SendText(int erase, const std::wstring &text, WORD tail, const std::vector<LateKey> &late)
{
    std::vector<INPUT> in;
    // Ctrl, Alt or Win already pressed for the next shortcut (Alt+Shift, Ctrl+Shift, Win+Space) would turn each
    // Backspace into Ctrl+Backspace, which deletes a whole word. They are let go here and pressed again at the end.
    std::vector<ModKey> held;
    bool altWin = false;
    for (const ModKey &m : kCtrlAltWin)
        if (GetAsyncKeyState(m.vk) & 0x8000) {
            held.push_back(m);
            altWin |= m.vk != VK_LCONTROL && m.vk != VK_RCONTROL;
        }
    // Alt and Win are let go while Ctrl is down, so that no menu bar or Start menu opens
    if (altWin) AddKey(in, VK_LCONTROL, 0x1D, 0);
    for (const ModKey &m : held)
        if (m.vk != VK_LCONTROL) AddKey(in, m.vk, m.sc, m.ext | KEYEVENTF_KEYUP);
    if (altWin || (!held.empty() && held[0].vk == VK_LCONTROL)) AddKey(in, VK_LCONTROL, 0x1D, KEYEVENTF_KEYUP);
    for (int i = 0; i < erase; i++) {
        AddKey(in, VK_BACK, 0x0E, 0);
        AddKey(in, VK_BACK, 0x0E, KEYEVENTF_KEYUP);
    }
    for (wchar_t c : text) {
        AddKey(in, 0, c, KEYEVENTF_UNICODE);
        AddKey(in, 0, c, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
    }
    if (tail) {
        WORD sc = (WORD)MapVirtualKeyW(tail, MAPVK_VK_TO_VSC);
        AddKey(in, tail, sc, 0);
        AddKey(in, tail, sc, KEYEVENTF_KEYUP);
    }
    for (const ModKey &m : held) AddKey(in, m.vk, m.sc, m.ext);
    AddLate(in, late);
    if (!in.empty()) SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
}

void SendCtrl(WORD vk)
{
    std::vector<INPUT> in;
    WORD ctrl = (WORD)MapVirtualKeyW(VK_CONTROL, MAPVK_VK_TO_VSC), sc = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    // A Shift or Alt still held (Shift+Pause, Alt+Pause) would turn Ctrl+C into Ctrl+Shift+C or Ctrl+Alt+C.
    if (GetAsyncKeyState(VK_LSHIFT) & 0x8000) AddKey(in, VK_LSHIFT, 0x2A, KEYEVENTF_KEYUP);
    if (GetAsyncKeyState(VK_RSHIFT) & 0x8000) AddKey(in, VK_RSHIFT, 0x36, KEYEVENTF_KEYUP);
    AddKey(in, VK_CONTROL, ctrl, 0);
    // Alt is let go while Ctrl is down, so the program does not open its menu bar
    if (GetAsyncKeyState(VK_LMENU) & 0x8000) AddKey(in, VK_LMENU, 0x38, KEYEVENTF_KEYUP);
    if (GetAsyncKeyState(VK_RMENU) & 0x8000) AddKey(in, VK_RMENU, 0x38, KEYEVENTF_KEYUP | KEYEVENTF_EXTENDEDKEY);
    AddKey(in, vk, sc, 0);
    AddKey(in, vk, sc, KEYEVENTF_KEYUP);
    AddKey(in, VK_CONTROL, ctrl, KEYEVENTF_KEYUP);
    SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
}

// Keeps the message loop (and with it the hooks) running while waiting.
template <class Done> void Pump(DWORD ms, Done done)
{
    DWORD start = GetTickCount();
    for (;;) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) {
                PostQuitMessage((int)m.wParam);
                return;
            }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (done()) return;
        DWORD spent = GetTickCount() - start;
        if (spent >= ms) return;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, std::min<DWORD>(ms - spent, 10), QS_ALLINPUT);
    }
}

// ------------------------------------------------------------------ clipboard (selected text)
struct ClipItem {
    UINT format;
    HGLOBAL data;
};

bool OpenClip()
{
    for (int i = 0; i < 20; i++) {
        if (OpenClipboard(g_wnd)) return true;
        Sleep(10);
    }
    return false;
}

// Keeps what we put on the clipboard out of the Win+V history and the cloud clipboard.
void MarkPrivate()
{
    static const UINT formats[] = {RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"),
                                   RegisterClipboardFormatW(L"CanIncludeInClipboardHistory"),
                                   RegisterClipboardFormatW(L"CanUploadToCloudClipboard")};
    for (UINT f : formats) {
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
        if (!g) continue;
        *(DWORD *)GlobalLock(g) = 0;
        GlobalUnlock(g);
        if (!SetClipboardData(f, g)) GlobalFree(g);
    }
}

std::vector<ClipItem> SaveClipboard()
{
    std::vector<ClipItem> items;
    if (!OpenClip()) return items;
    for (UINT f = EnumClipboardFormats(0); f; f = EnumClipboardFormats(f)) {
        if (f == CF_BITMAP || f == CF_METAFILEPICT || f == CF_PALETTE || f == CF_ENHMETAFILE || f == CF_OWNERDISPLAY ||
            f == CF_DSPBITMAP || f == CF_DSPMETAFILEPICT || f == CF_DSPENHMETAFILE ||
            (f >= CF_PRIVATEFIRST && f <= CF_PRIVATELAST) || (f >= CF_GDIOBJFIRST && f <= CF_GDIOBJLAST))
            continue;  // not plain memory; bitmaps are rebuilt by Windows from CF_DIB
        HANDLE h = GetClipboardData(f);
        SIZE_T n = h ? GlobalSize(h) : 0;
        if (!n || n > (SIZE_T(64) << 20)) continue;
        void *src = GlobalLock(h);
        if (!src) continue;
        HGLOBAL copy = GlobalAlloc(GMEM_MOVEABLE, n);
        if (copy) {
            memcpy(GlobalLock(copy), src, n);
            GlobalUnlock(copy);
            items.push_back({f, copy});
        }
        GlobalUnlock(h);
    }
    CloseClipboard();
    return items;
}

void RestoreClipboard(std::vector<ClipItem> &items)
{
    if (!OpenClip()) {
        for (auto &i : items) GlobalFree(i.data);
        return;
    }
    EmptyClipboard();
    for (auto &i : items)
        if (!SetClipboardData(i.format, i.data)) GlobalFree(i.data);
    if (!items.empty()) MarkPrivate();
    CloseClipboard();
    items.clear();
}

std::wstring ClipText()
{
    std::wstring s;
    if (!OpenClip()) return s;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT))
        if (const wchar_t *p = (const wchar_t *)GlobalLock(h)) {
            s.assign(p, wcsnlen(p, GlobalSize(h) / sizeof(wchar_t)));
            GlobalUnlock(h);
        }
    CloseClipboard();
    return s;
}

void SetClipText(const std::wstring &s)
{
    if (!OpenClip()) return;
    EmptyClipboard();
    if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * sizeof(wchar_t))) {
        wchar_t *p = (wchar_t *)GlobalLock(g);
        memcpy(p, s.c_str(), (s.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(g);
        if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
    }
    MarkPrivate();
    CloseClipboard();
}

// Cyrillic to Latin letters (Russian and Ukrainian), lower case.
const wchar_t *TranslitOf(wchar_t c)
{
    static const wchar_t *const ru[] = {L"a", L"b", L"v", L"g", L"d", L"e", L"zh", L"z", L"i", L"y", L"k", L"l",
                                        L"m", L"n", L"o", L"p", L"r", L"s", L"t", L"u", L"f", L"kh", L"ts", L"ch",
                                        L"sh", L"shch", L"", L"y", L"", L"e", L"yu", L"ya"};
    if (c >= 0x430 && c <= 0x44F) return ru[c - 0x430];
    switch (c) {
    case 0x451: return L"yo";  // ё
    case 0x454: return L"ye";  // є
    case 0x456: return L"i";   // і
    case 0x457: return L"yi";  // ї
    case 0x491: return L"g";   // ґ
    }
    return nullptr;
}

std::wstring Translit(const std::wstring &s)
{
    std::wstring out;
    for (size_t i = 0; i < s.size(); i++) {
        wchar_t c = s[i], low = c;
        bool upper = IsCharUpperW(c) != 0;
        if (upper) CharLowerBuffW(&low, 1);
        const wchar_t *t = TranslitOf(low);
        if (!t) {
            out += c;
            continue;
        }
        std::wstring part = t;
        if (upper && !part.empty()) {
            // a word in capitals stays in capitals: ЖУК -> ZHUK, Жук -> Zhuk
            bool allCaps = (i + 1 < s.size() && IsCharUpperW(s[i + 1])) || (i > 0 && IsCharUpperW(s[i - 1]));
            if (allCaps)
                CharUpperBuffW(part.data(), (DWORD)part.size());
            else
                CharUpperBuffW(part.data(), 1);
        }
        out += part;
    }
    return out;
}

std::wstring ChangeCase(std::wstring s)
{
    bool anyLower = std::any_of(s.begin(), s.end(), [](wchar_t c) { return IsCharLowerW(c) != 0; });
    if (anyLower)
        CharUpperBuffW(s.data(), (DWORD)s.size());
    else
        CharLowerBuffW(s.data(), (DWORD)s.size());
    return s;
}

// In a terminal Ctrl+C stops the running program or clears the typed line, so the selection is not touched there.
bool IsTerminal(HWND fg)
{
    wchar_t cls[64];
    if (!fg || !GetClassNameW(fg, cls, ARRAYSIZE(cls))) return false;
    for (const wchar_t *t : {L"ConsoleWindowClass", L"CASCADIA_HOSTING_WINDOW_CLASS", L"mintty", L"PuTTY", L"KiTTY"})
        if (_wcsicmp(cls, t) == 0) return true;
    return false;
}

// Copies the selection, changes it (layout, case or transliteration), pastes it back, restores the clipboard.
void ConvertSelection(int mode)
{
    if (g_selBusy || IsTerminal(GetForegroundWindow())) return;
    g_selBusy = true;
    HWND target;
    HKL en, ru;
    FindLayouts(FocusLayout(&target), &en, &ru);
    if ((en && ru) || mode != SEL_LAYOUT) {
        std::vector<ClipItem> saved = SaveClipboard();
        if (OpenClip()) {
            EmptyClipboard();
            CloseClipboard();
        }
        DWORD seq = GetClipboardSequenceNumber();
        SendCtrl('C');
        std::wstring text;
        Pump(500, [&] {
            if (GetClipboardSequenceNumber() == seq) return false;
            text = ClipText();
            return !text.empty();
        });
        if (!text.empty()) {
            if (mode == SEL_LAYOUT) {
                bool toRu = ls_latin_wins((const ls_char *)text.data(), (int)text.size()) != 0;
                SetClipText(MapText(text, en, ru, toRu));
                SendCtrl('V');
                SwitchLayout(target, toRu ? ru : en);
            } else {
                SetClipText(mode == SEL_CASE ? ChangeCase(text) : Translit(text));
                SendCtrl('V');
            }
            Pump(300, [] { return false; });  // let the program paste before the clipboard is restored
        }
        RestoreClipboard(saved);
    }
    g_selBusy = false;
}

void RunActions()
{
    while (!g_actions.empty()) {
        Action a = std::move(g_actions.front());
        g_actions.pop_front();
        if (a.selection) {
            ConvertSelection(a.selection);
            continue;
        }
        HWND now = nullptr;
        FocusLayout(&now);
        if (GetAncestor(now, GA_ROOT) != GetAncestor(a.target, GA_ROOT)) {  // another window came to the front meanwhile: its text must not be erased
            SendText(0, L"", 0, a.late);
            continue;
        }
        SendText(a.erase, a.text, a.tail, a.late);
        SwitchLayout(a.target, a.hkl);
        if (g_optSound) MessageBeep(MB_OK);
        if (!a.learn.empty()) AddException(a.learn);
    }
}

void Queue(Action a)
{
    g_actions.push_back(std::move(a));
    PostMessageW(g_wnd, WM_LS_RUN, 0, 0);
}

// ------------------------------------------------------------------ typing tracker (runs inside the hook)
bool Held(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

// A fix is queued but not typed yet.
bool FixPending() { return !g_actions.empty() && !g_actions.back().selection; }

bool EndsWithSpace() { return !g_buf.empty() && g_buf.back().vk == VK_SPACE; }

bool IsCharVk(DWORD vk)
{
    return (vk >= 0x30 && vk <= 0x39) || (vk >= 0x41 && vk <= 0x5A) || (vk >= 0xBA && vk <= 0xC0) ||
           (vk >= 0xDB && vk <= 0xDF) || vk == 0xE2;
}

void ClearBuf()
{
    g_buf.clear();
    g_bufHkl = g_bufLayout = nullptr;
    g_lastAuto.clear();
}

void PushKey(WORD vk, WORD sc, bool shift) { g_buf.push_back({vk, sc, shift, g_caps}); }

std::wstring Lower(std::wstring s)
{
    ls_lower_str((ls_char *)s.data(), (int)s.size());
    return s;
}

// Pause / double Shift: retype the last word in the next layout, or fix the selection.
void ManualConvert()
{
    bool any = std::any_of(g_buf.begin(), g_buf.end(), [](const Key &k) { return k.vk != VK_SPACE; });
    if (!any) {
        Queue({SEL_LAYOUT});
        return;
    }
    HWND target;
    HKL cur = FocusLayout(&target);
    if (g_bufLayout) cur = g_bufLayout;
    HKL next = NextLayout(cur);
    if (!next || next == cur) return;
    std::wstring old = Render(g_buf, cur);
    Queue({false, (int)old.size(), Render(g_buf, next), 0, target, next, g_lastAuto});
    g_lastAuto.clear();  // undoing an auto-fix teaches FastRevers the word (see Action::learn)
    g_bufLayout = next;
}

// Space after a word: true when the word gets fixed (the Space is then swallowed and sent again after the fix).
bool TryAuto()
{
    if (g_fgExcluded) return false;
    HWND target;
    HKL cur = FocusLayout(&target);
    if (g_bufLayout) cur = g_bufLayout;
    if (IsPasswordBox(target)) return false;
    HKL en, ru;
    FindLayouts(cur, &en, &ru);
    if (!en || !ru) return false;
    bool curIsEn;
    if (Lang(cur) == kLangEn)
        curIsEn = true;
    else if (IsOther(cur))
        curIsEn = false;
    else
        return false;
    HKL alt = curIsEn ? ru : en;
    std::wstring curText = Render(g_buf, cur), altText = Render(g_buf, alt);
    const std::wstring &e = curIsEn ? curText : altText, &r = curIsEn ? altText : curText;
    if (!ls_should_switch_lang((const ls_char *)e.data(), (int)e.size(), (const ls_char *)r.data(), (int)r.size(),
                               curIsEn, CoreLang(ru)))
        return false;
    Queue({false, (int)curText.size(), altText, VK_SPACE, target, alt, L""});
    PushKey(VK_SPACE, 0x39, false);
    g_bufLayout = alt;
    g_lastAuto = Lower(curText);
    return true;
}

// Space after a word like "HEllo": true when it gets fixed to "Hello".
bool TryTwoCaps()
{
    if (g_fgExcluded) return false;
    HWND target;
    HKL cur = FocusLayout(&target);
    if (g_bufLayout) cur = g_bufLayout;
    if (IsPasswordBox(target)) return false;
    std::wstring w = Render(g_buf, cur);
    if (w.size() < 4) return false;
    for (size_t i = 0; i < w.size(); i++) {
        bool up = IsCharUpperW(w[i]) != 0, low = IsCharLowerW(w[i]) != 0;
        if (i < 2 ? !up : !low) return false;  // exactly two capitals, then only small letters
    }
    std::wstring low = Lower(w);
    if (ls_exc_has_word((const ls_char *)low.data(), (int)low.size())) return false;
    Queue({SEL_NONE, (int)w.size(), w.substr(0, 1) + low.substr(1), VK_SPACE, target, cur, L""});
    PushKey(VK_SPACE, 0x39, false);
    return true;
}

void SwitchByKey()
{
    HWND target;
    HKL cur = FocusLayout(&target);
    SwitchLayout(target, NextLayout(cur));
    ClearBuf();
}

// The hotkeys set in the settings window; true when one was pressed (the key is then swallowed).
bool OnHotkey(DWORD vk)
{
    if (Held(VK_LWIN) || Held(VK_RWIN)) return false;  // Win+Pause and the like belong to Windows
    WORD mods = (Held(VK_SHIFT) ? HOTKEYF_SHIFT : 0) | (Held(VK_CONTROL) ? HOTKEYF_CONTROL : 0) |
                (Held(VK_MENU) ? HOTKEYF_ALT : 0);
    WORD k = (WORD)((mods << 8) | (vk & 0xFF));
    // Ctrl+Pause comes as VK_CANCEL: it is the same key
    WORD k2 = vk == VK_CANCEL ? (WORD)((mods << 8) | VK_PAUSE) : k;
    for (int i = 0; i < HK_COUNT; i++) {
        if (!g_hk[i] || (g_hk[i] != k && g_hk[i] != k2)) continue;
        switch (i) {
        case HK_WORD: ManualConvert(); break;
        case HK_SEL: Queue({SEL_LAYOUT}); break;
        case HK_CASE: Queue({SEL_CASE}); break;
        case HK_TRANSLIT: Queue({SEL_TRANSLIT}); break;
        }
        return true;
    }
    return false;
}

void CheckForeground()
{
    HWND fg = GetForegroundWindow();
    if (fg == g_lastFg) return;
    g_lastFg = fg;
    std::wstring name = ProgramName(fg);
    g_fgExcluded = ls_app_excluded((const ls_char *)name.data(), (int)name.size()) != 0;
    g_fgRemote = IsRemoteViewer(name);
    ClearBuf();
}

// true = swallow the key
bool OnKey(DWORD vk, DWORD sc, bool down)
{
    if (g_settingsWnd && GetForegroundWindow() == g_settingsWnd) return false;
    CheckForeground();
    if (g_fgRemote) {
        if (vk == VK_CAPITAL) {
            if (down && !g_capsDown) g_caps = !g_caps;
            g_capsDown = down;
        }
        g_shiftDown[0] = g_shiftDown[1] = g_shiftClean = g_rctrlDown = g_rctrlClean = false;
        g_lastTap = 0;
        return false;
    }
    if (vk == VK_CAPITAL && g_switchKey == SWK_CAPS && !Held(VK_SHIFT)) {
        // Caps Lock switches the layout; Shift+Caps Lock still turns capitals on and off
        bool repeat = down && g_capsDown;
        g_capsDown = down;
        if (down && !repeat) SwitchByKey();
        return true;
    }
    if (vk == VK_CAPITAL) {
        if (down && !g_capsDown) g_caps = !g_caps;
        g_capsDown = down;
    }
    if (vk == VK_RCONTROL && g_switchKey == SWK_RCTRL) {
        DWORD now = GetTickCount();
        if (down) {
            if (!g_rctrlDown) {  // not auto-repeat
                g_rctrlDown = true;
                g_rctrlClean = !Held(VK_LCONTROL) && !Held(VK_SHIFT) && !Held(VK_MENU);
                g_rctrlDownAt = now;
            }
        } else {
            if (g_rctrlClean && now - g_rctrlDownAt <= kTapMaxHold) SwitchByKey();
            g_rctrlDown = g_rctrlClean = false;
        }
        return false;
    }
    if (vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_SHIFT) {
        int side = vk == VK_RSHIFT ? 1 : 0;
        DWORD now = GetTickCount();
        if (down) {
            if (!g_shiftDown[side]) {  // not auto-repeat
                g_shiftDown[side] = true;
                g_shiftClean = !g_shiftDown[1 - side] && !Held(VK_CONTROL) && !Held(VK_MENU) && !Held(VK_LWIN) &&
                               !Held(VK_RWIN);
                g_shiftDownAt = now;
            }
        } else {
            g_shiftDown[side] = false;
            bool tap = g_shiftClean && now - g_shiftDownAt <= kTapMaxHold;
            g_shiftClean = false;
            if (tap && g_optShift) {
                if (g_lastTap && now - g_lastTap <= kDoubleTapGap) {
                    g_lastTap = 0;
                    ManualConvert();
                } else {
                    g_lastTap = now;
                }
            } else {
                g_lastTap = 0;
            }
        }
        return false;
    }
    if (!down) return false;
    g_shiftClean = false;  // something was pressed together with Shift: not a tap
    g_lastTap = 0;
    switch (vk) {
    case VK_CAPITAL:
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
    case VK_MENU: case VK_LMENU: case VK_RMENU:
    case VK_LWIN: case VK_RWIN:
        return false;
    }
    g_rctrlClean = false;  // Right Ctrl was a part of a shortcut, not a press of its own
    if (OnHotkey(vk)) return true;
    if (Held(VK_CONTROL) || Held(VK_MENU) || Held(VK_LWIN) || Held(VK_RWIN)) {
        ClearBuf();
        return false;
    }
    if (vk == VK_BACK) {
        if (g_optBackUndo && !g_lastAuto.empty() && EndsWithSpace()) {
            // Backspace right after an auto-fix: it deletes the Space, then the word comes back as typed
            g_buf.pop_back();
            ManualConvert();
            return false;
        }
        if (!g_buf.empty()) g_buf.pop_back();
        g_lastAuto.clear();
        return false;
    }
    if (vk == VK_SPACE) {
        if (g_buf.empty()) return false;
        if (!EndsWithSpace() && g_optAuto && TryAuto()) return true;
        if (!EndsWithSpace() && g_optTwoCaps && TryTwoCaps()) return true;
        PushKey(VK_SPACE, 0x39, false);
        return false;
    }
    if (IsCharVk(vk)) {
        HKL cur = FocusLayout(nullptr);
        if (FixPending() && g_actions.back().hkl) cur = g_actions.back().hkl;  // about to be switched
        HKL expected = g_bufLayout ? g_bufLayout : g_bufHkl;
        if (EndsWithSpace() || g_buf.size() >= 100 || (expected && cur != expected))
            ClearBuf();  // a new word, or the layout was switched in the middle of one
        g_lastAuto.clear();
        g_bufLayout = nullptr;
        g_bufHkl = cur;
        PushKey((WORD)vk, (WORD)sc, Held(VK_SHIFT));
        return false;
    }
    ClearBuf();  // arrows, Tab, Enter, Delete...: the caret moved or the word ended
    return false;
}

// A key pressed before the queued fix is typed would be erased by its Backspaces: it is typed after the fix.
bool HoldBack(const KBDLLHOOKSTRUCT *k)
{
    switch (k->vkCode) {
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
    case VK_MENU: case VK_LMENU: case VK_RMENU: case VK_LWIN: case VK_RWIN:
    case VK_CAPITAL: case VK_NUMLOCK: case VK_SCROLL: case VK_PACKET:
        return false;
    }
    if (!FixPending() || Held(VK_LWIN) || Held(VK_RWIN)) return false;
    g_actions.back().late.push_back({(WORD)k->vkCode, (WORD)k->scanCode, (k->flags & LLKHF_EXTENDED) != 0,
                                     Held(VK_SHIFT), Held(VK_CONTROL), Held(VK_MENU)});
    return true;
}

LRESULT CALLBACK KeyboardProc(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION) {
        const KBDLLHOOKSTRUCT *k = (const KBDLLHOOKSTRUCT *)lp;
        if (k->dwExtraInfo != kMagic) {
            bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN, pending = FixPending();
            if (OnKey(k->vkCode, k->scanCode, down)) return 1;
            if (down && pending && HoldBack(k)) return 1;
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

LRESULT CALLBACK MouseProc(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION &&
        (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN || wp == WM_XBUTTONDOWN)) {
        ClearBuf();  // the caret may have moved
        g_lastTap = 0;
        g_shiftClean = false;
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

// ------------------------------------------------------------------ start with Windows
std::wstring Quoted(const std::wstring &s) { return L"\"" + s + L"\""; }

void Balloon(const wchar_t *title, const wchar_t *text);
bool g_balloonUpdate = false;  // the balloon on screen offers an update: a click on it installs it

// The Store package cannot use the Run key (its registry writes stay inside the package): it starts with
// Windows through its startup task. The WinRT calls run on a helper thread in the multithreaded apartment,
// so the UI thread needs no COM; each call takes a few milliseconds.
namespace startup_task {
namespace AM = ABI::Windows::ApplicationModel;
namespace WF = ABI::Windows::Foundation;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;

enum class Op { Query, Enable, Disable };
struct Job {
    Op op;
    int state;  // AM::StartupTaskState after the call, -1 when the task could not be reached
};

bool Wait(IUnknown *operation)
{
    ComPtr<WF::IAsyncInfo> info;
    if (FAILED(operation->QueryInterface(IID_PPV_ARGS(&info)))) return false;
    WF::AsyncStatus s = WF::AsyncStatus::Started;
    for (int i = 0; i < 1000 && SUCCEEDED(info->get_Status(&s)) && s == WF::AsyncStatus::Started; i++) Sleep(10);
    return s == WF::AsyncStatus::Completed;
}

DWORD WINAPI Thread(void *param)
{
    Job &job = *static_cast<Job *>(param);
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 0;
    {
        ComPtr<AM::IStartupTaskStatics> statics;
        ComPtr<WF::IAsyncOperation<AM::StartupTask *>> get;
        ComPtr<AM::IStartupTask> task;
        AM::StartupTaskState state;
        if (SUCCEEDED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_ApplicationModel_StartupTask).Get(),
                                             IID_PPV_ARGS(&statics))) &&
            SUCCEEDED(statics->GetAsync(HStringReference(kStartupTaskId).Get(), &get)) && Wait(get.Get()) &&
            SUCCEEDED(get->GetResults(&task))) {
            if (job.op == Op::Enable) {
                ComPtr<WF::IAsyncOperation<AM::StartupTaskState>> request;
                if (SUCCEEDED(task->RequestEnableAsync(&request)) && Wait(request.Get()) &&
                    SUCCEEDED(request->GetResults(&state)))
                    job.state = state;
            } else {
                if (job.op == Op::Disable) task->Disable();
                if (SUCCEEDED(task->get_State(&state))) job.state = state;
            }
        }
    }
    RoUninitialize();
    return 0;
}

int Call(Op op)
{
    Job job{op, -1};
    if (HANDLE t = CreateThread(nullptr, 0, Thread, &job, 0, nullptr)) {
        WaitForSingleObject(t, INFINITE);  // Wait() gives up after 10 s
        CloseHandle(t);
    }
    return job.state;
}

bool IsOn(int state) { return state == AM::StartupTaskState_Enabled || state == AM::StartupTaskState_EnabledByPolicy; }
}  // namespace startup_task

bool StartupEnabled()
{
    if (g_packaged) return startup_task::IsOn(startup_task::Call(startup_task::Op::Query));
    wchar_t value[MAX_PATH * 4];
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunName, RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS)
        return false;
    if (_wcsicmp(value, Quoted(g_exe).c_str()) != 0) return false;
    BYTE approved[12];
    size = sizeof(approved);
    if (RegGetValueW(HKEY_CURRENT_USER, kApprovedKey, kRunName, RRF_RT_REG_BINARY, nullptr, approved, &size) ==
            ERROR_SUCCESS &&
        size >= 1 && (approved[0] & 1))
        return false;  // turned off in Settings > Apps > Startup
    return true;
}

void SetStartup(bool on)
{
    if (g_packaged) {
        using namespace startup_task;
        if (!on) {
            Call(Op::Disable);
        } else if (!IsOn(Call(Op::Enable))) {  // switched off by the user in Windows settings: only they can undo it
            Balloon(T(L"Автозапуск выключен в Windows", L"Startup is turned off in Windows"),
                    T(L"Включите FastRevers в «Параметры» → «Приложения» → «Автозагрузка».",
                      L"Turn FastRevers on in Settings > Apps > Startup."));
        }
        return;
    }
    if (on) {
        std::wstring v = Quoted(g_exe);
        RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunName, REG_SZ, v.c_str(), (DWORD)((v.size() + 1) * 2));
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kApprovedKey, kRunName);
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunName);
    }
}

// Older versions started with Windows under their own names ("LiteSwitcher", "LS"): move that entry over to
// FastRevers.exe once. The newest one decides: if it was switched off in Settings > Apps > Startup, autostart
// stays off; a "turned off" mark the user set for FastRevers there is left as it is too.
void AdoptOldStartup()
{
    bool decided = false;
    for (const OldName &o : kOldNames) {
        wchar_t value[MAX_PATH * 4];
        DWORD size = sizeof(value);
        if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, o.run, RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS)
            continue;
        std::wstring exe = std::wstring(L"\\") + o.exe;
        CharLowerW(value);
        CharLowerW(exe.data());
        if (!wcsstr(value, exe.c_str())) continue;  // some other program with that name
        BYTE approved[12];
        size = sizeof(approved);
        bool off = RegGetValueW(HKEY_CURRENT_USER, kApprovedKey, o.run, RRF_RT_REG_BINARY, nullptr, approved,
                                &size) == ERROR_SUCCESS &&
                   size >= 1 && (approved[0] & 1);
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, o.run);
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kApprovedKey, o.run);
        if (!g_oldExe) g_oldExe = o.exe;
        if (!decided && !off) {
            std::wstring v = Quoted(g_exe);
            RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunName, REG_SZ, v.c_str(), (DWORD)((v.size() + 1) * 2));
            g_adoptedStartup = true;
        }
        decided = true;
    }
}

// A running older version (LiteSwitcher.exe or LS.exe) is closed so that FastRevers.exe takes over without a
// restart. Returns false when the running copy is FastRevers itself.
bool RetireOldName()
{
    HWND w = FindWindowW(kWndClass, nullptr);
    DWORD pid = 0;
    if (!w || !GetWindowThreadProcessId(w, &pid)) return false;
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (!p) return false;
    wchar_t path[MAX_PATH * 4];
    DWORD n = ARRAYSIZE(path);
    const wchar_t *oldExe = nullptr;
    if (QueryFullProcessImageNameW(p, 0, path, &n)) {
        const wchar_t *name = wcsrchr(path, L'\\');
        name = name ? name + 1 : path;
        for (const OldName &o : kOldNames)
            if (_wcsicmp(name, o.exe) == 0) oldExe = o.exe;
    }
    bool closed = false;
    if (oldExe) {
        PostMessageW(w, WM_CLOSE, 0, 0);  // older versions quit on WM_CLOSE: tray icon and hooks are removed
        closed = WaitForSingleObject(p, 5000) == WAIT_OBJECT_0;
    }
    CloseHandle(p);
    if (closed) {
        g_closedOld = true;
        g_oldExe = oldExe;
    }
    return closed;
}

// The AutoHotkey version (LS.ahk) would fix every word twice. FastRevers does not close it or change its
// autostart: it only tells the user what to do.
BOOL CALLBACK FindScriptVersion(HWND w, LPARAM found)
{
    wchar_t cls[32], title[1024];
    if (GetClassNameW(w, cls, ARRAYSIZE(cls)) && wcscmp(cls, L"AutoHotkey") == 0 &&
        GetWindowTextW(w, title, ARRAYSIZE(title))) {
        CharLowerW(title);
        if (wcsstr(title, L"\\ls.ahk")) {
            *reinterpret_cast<bool *>(found) = true;
            return FALSE;
        }
    }
    return TRUE;
}

void WarnScriptVersion()
{
    bool running = false, shortcut = false;
    EnumWindows(FindScriptVersion, reinterpret_cast<LPARAM>(&running));
    PWSTR dir = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Startup, 0, nullptr, &dir))) {
        std::string data;
        const char wide[] = "L\0S\0.\0a\0h\0k\0";
        shortcut = ReadAll(std::wstring(dir) + L"\\LS.lnk", data) &&
                   (data.find("LS.ahk") != std::string::npos || data.find(std::string(wide, 12)) != std::string::npos);
    }
    CoTaskMemFree(dir);
    if (!running && !shortcut) return;
    std::wstring text;
    if (running)
        text = T(L"Запущена старая версия LS.ahk. Закройте её (значок AutoHotkey у часов → Exit), иначе слова будут "
                 L"исправляться дважды.",
                 L"An old LS.ahk is running. Close it (AutoHotkey icon near the clock → Exit), otherwise words will be "
                 L"fixed twice.");
    if (shortcut) {
        if (!text.empty()) text += L"\n\n";
        text += T(L"В автозагрузке остался ярлык LS.lnk старой версии. Удалите его из папки shell:startup "
                  L"(Win+R → shell:startup), иначе она запустится снова. Чтобы с Windows запускался FastRevers, "
                  L"включите в его меню «Запускать вместе с Windows».",
                  L"The old version's LS.lnk shortcut is still in the Startup folder. Delete it from shell:startup "
                  L"(Win+R → shell:startup), or the old version will start again. To start FastRevers with "
                  L"Windows, tick “Start with Windows” in its menu.");
    }
    MessageBoxW(nullptr, text.c_str(), L"FastRevers", MB_ICONWARNING | MB_SETFOREGROUND);
}

// ------------------------------------------------------------------ update check
// Owner's rule (12.12.2026): every copy checks for a new version at least every 12 hours and updates in one
// click. SignPath's condition for free code signing: the program goes online only if the user asked for it,
// so the check runs only after the user said yes in the window at first start (or ticked it in the menu).
// The request is a plain GET of fastrevers.com/version.json with the User-Agent "FastRevers": nothing typed,
// no settings, no identifiers. The Store package does not check: the Store updates it.
// Installed = put in place by FastRevers-Setup.exe (%LOCALAPPDATA%\Programs\FastRevers); it updates itself in
// that folder exactly like the portable copy does next to its own exe.
enum class Channel { Portable, Installed, Scoop, Winget, Store };

std::wstring InstallDir();

Channel GetChannel()
{
    if (g_packaged) return Channel::Store;
    std::wstring e = g_exe;
    for (auto &c : e) c = (wchar_t)towlower(c);
    if (e.find(L"\\scoop\\apps\\fastrevers\\") != std::wstring::npos) return Channel::Scoop;
    if (e.find(L"\\microsoft\\winget\\packages\\") != std::wstring::npos) return Channel::Winget;
    std::wstring exeDir = g_exe.substr(0, g_exe.find_last_of(L"\\/"));
    if (_wcsicmp(exeDir.c_str(), InstallDir().c_str()) == 0) return Channel::Installed;
    return Channel::Portable;
}

// Updates are installed by FastRevers itself (not by a package manager or the Store).
bool SelfUpdating() { Channel c = GetChannel(); return c == Channel::Portable || c == Channel::Installed; }

#if defined(_M_ARM64)
const char kZipName[] = "FastRevers-Windows-arm64.zip";
#else
const char kZipName[] = "FastRevers-Windows.zip";
#endif

#ifdef LS_TEST_UPDATE
std::wstring TestEnv(const wchar_t *name)
{
    wchar_t buf[1024];
    DWORD n = GetEnvironmentVariableW(name, buf, 1024);
    return n && n < 1024 ? std::wstring(buf, n) : std::wstring();
}
std::string CurrentVersion()
{
    std::wstring v = TestEnv(L"FR_FAKE_VERSION");
    std::string out = LS_VERSION;
    if (!v.empty()) {
        out.clear();
        for (wchar_t c : v) out += (char)c;  // ASCII digits and dots
    }
    return out;
}
#else
std::string CurrentVersion() { return LS_VERSION; }
#endif

int g_updOn = -1;            // -1: not asked yet, 0: off, 1: on
long long g_updLast = 0;     // time of the last check (seconds since 1970)
std::string g_updLatest;     // newer version found, empty if none
std::string g_updJson;       // version.json it came from (holds the SHA-256 of the archives)
bool g_updBusy = false;      // a check or a download is running
int g_updAuto = 0;           // the menu tick "Install updates automatically"; off: a balloon offers the update
bool g_updPending = false;   // found by a scheduled check, waits to be installed by itself
bool g_updQuiet = false;     // the running download was started by itself: a balloon, not a window, if it fails
bool g_justUpdated = false;  // started by the previous version after it replaced itself
ULONGLONG g_startTick = 0;

std::wstring Wide(const std::string &s) { return std::wstring(s.begin(), s.end()); }  // ASCII only

void LoadUpdateOptions()
{
    g_updOn = (int)GetPrivateProfileIntW(L"Update", L"Check", -1, g_ini.c_str());
    if (g_updOn > 1) g_updOn = 1;
    wchar_t buf[32];
    GetPrivateProfileStringW(L"Update", L"Last", L"0", buf, 32, g_ini.c_str());
    g_updLast = _wtoi64(buf);
    g_updAuto = GetPrivateProfileIntW(L"Update", L"Auto", 0, g_ini.c_str()) ? 1 : 0;
}

void SaveUpdateOptions()
{
    WritePrivateProfileStringW(L"Update", L"Check", g_updOn > 0 ? L"1" : L"0", g_ini.c_str());
    WritePrivateProfileStringW(L"Update", L"Last", std::to_wstring(g_updLast).c_str(), g_ini.c_str());
    WritePrivateProfileStringW(L"Update", L"Auto", g_updAuto ? L"1" : L"0", g_ini.c_str());
}

// A window with our own buttons; returns the id of the button pressed.
int Ask(const wchar_t *title, const wchar_t *text, const TASKDIALOG_BUTTON *buttons, UINT count, int def)
{
    TASKDIALOGCONFIG c{sizeof(c)};
    c.hwndParent = nullptr;
    c.hInstance = g_inst;
    c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
    c.pszWindowTitle = L"FastRevers";
    c.pszMainIcon = MAKEINTRESOURCEW(IDI_LS);
    c.pszMainInstruction = title;
    c.pszContent = text;
    c.cButtons = count;
    c.pButtons = buttons;
    c.nDefaultButton = def;
    int pressed = IDCANCEL;
    if (FAILED(TaskDialogIndirect(&c, &pressed, nullptr, nullptr))) return IDCANCEL;
    return pressed;
}

void AskConsent()
{
    const TASKDIALOG_BUTTON b[] = {{IDYES, T(L"Проверять", L"Check")}, {IDNO, T(L"Не сейчас", L"Not now")}};
    int r = Ask(T(L"Проверять новые версии FastRevers?", L"Check for new versions of FastRevers?"),
                T(L"Раз в 12 часов программа будет узнавать на fastrevers.com номер последней версии. Набранный "
                  L"текст, настройки и исключения никуда не отправляются. Изменить можно в меню.",
                  L"Every 12 hours FastRevers will look up the latest version number on fastrevers.com. Nothing you "
                  L"type, no settings and no exceptions are sent. You can change this in the menu."),
                b, 2, IDYES);
    g_updOn = r == IDYES ? 1 : 0;
    SaveUpdateOptions();
}

struct CheckJob {
    bool manual, ok;
    std::string json;
};

DWORD WINAPI CheckThread(void *param)
{
    auto *job = (CheckJob *)param;
#ifdef LS_TEST_UPDATE
    if (!TestEnv(L"FR_UPDATE_JSON").empty()) {
        job->ok = ReadAll(TestEnv(L"FR_UPDATE_JSON"), job->json);
        PostMessageW(g_wnd, WM_LS_CHECKED, 0, (LPARAM)job);
        return 0;
    }
#endif
    job->ok = upd::Get(upd::kVersionUrl, job->json, 64 * 1024);
    if (!PostMessageW(g_wnd, WM_LS_CHECKED, 0, (LPARAM)job)) delete job;
    return 0;
}

void StartCheck(bool manual)
{
    if (g_updBusy || GetChannel() == Channel::Store) return;
    g_updBusy = true;
    g_updLast = (long long)time(nullptr);
    SaveUpdateOptions();
    auto *job = new CheckJob{manual, false, {}};
    if (HANDLE t = CreateThread(nullptr, 0, CheckThread, job, 0, nullptr)) {
        CloseHandle(t);
    } else {
        delete job;
        g_updBusy = false;
    }
}

void UpdateBalloon()
{
    std::wstring title = T(L"Вышла FastRevers ", L"FastRevers ") + Wide(g_updLatest) + T(L"", L" is out");
    Balloon(title.c_str(), T(L"Нажмите здесь, чтобы обновить, или выберите «Обновить» в меню FastRevers.",
                             L"Click here to update, or choose “Update” in the FastRevers menu."));
    g_balloonUpdate = true;
}

void InstallUpdate();

// Installs a found update by itself, but only when nobody has touched the keyboard or mouse for a minute:
// FastRevers restarts in a second and must not do it in the middle of a word.
void TryAutoInstall()
{
    if (!g_updPending || g_updBusy) return;
#ifndef LS_TEST_UPDATE
    LASTINPUTINFO li{sizeof(li)};
    if (GetLastInputInfo(&li) && GetTickCount() - li.dwTime < 60 * 1000) return;
#endif
    g_updPending = false;
    g_updQuiet = true;
    InstallUpdate();
}

void OnChecked(CheckJob *job)
{
    g_updBusy = false;
    std::string v = job->ok ? upd::JsonString(job->json, "version") : std::string();
    if (!v.empty() && upd::CompareVersions(v, CurrentVersion()) > 0) {
        g_updLatest = v;
        g_updJson = job->json;
        if (job->manual) {
            std::wstring title = T(L"Вышла FastRevers ", L"FastRevers ") + Wide(v) + T(L"", L" is out");
            const TASKDIALOG_BUTTON b[] = {{IDYES, T(L"Обновить", L"Update")}, {IDNO, T(L"Позже", L"Later")}};
            if (Ask(title.c_str(), T(L"У вас версия " TEXT(LS_VERSION) L".", L"You have version " TEXT(LS_VERSION) L"."),
                    b, 2, IDYES) == IDYES)
                InstallUpdate();
        } else if (g_updAuto && SelfUpdating()) {
            g_updPending = true;  // installed by itself (TryAutoInstall); the new version then says so in a balloon
            TryAutoInstall();
        } else {
            UpdateBalloon();  // the pop-up: a click on it installs the update
#ifdef LS_TEST_UPDATE
            if (!TestEnv(L"FR_AUTO_INSTALL").empty()) InstallUpdate();
#endif
        }
    } else if (job->manual) {
        if (v.empty())
            Balloon(T(L"Не удалось проверить обновления", L"Could not check for updates"),
                    T(L"Нет связи с fastrevers.com. Попробуйте позже.", L"fastrevers.com could not be reached. Try again later."));
        else
            Balloon(T(L"Обновлений нет", L"No updates"),
                    T(L"У вас последняя версия FastRevers " TEXT(LS_VERSION) L".",
                      L"You have the latest version, FastRevers " TEXT(LS_VERSION) L"."));
    }
    delete job;
}

void OnUpdateTimer()
{
#ifndef LS_TEST_UPDATE
    if (g_updOn != 1 || g_updBusy || GetTickCount64() - g_startTick < kUpdateNotBefore) return;
#else
    if (g_updOn != 1 || g_updBusy) return;
#endif
    if (g_updPending) {
        TryAutoInstall();
        return;
    }
    long long now = (long long)time(nullptr);
    if (now - g_updLast >= kUpdateEvery || now < g_updLast) StartCheck(false);
}

void OpenReleases()
{
    ShellExecuteW(nullptr, L"open", L"https://github.com/U-Said/FastRevers/releases/latest", nullptr, nullptr,
                  SW_SHOWNORMAL);
}

// Installed by a package manager: it keeps track of the version, so FastRevers only shows its command.
void ShowPackageCommand(const wchar_t *manager, const wchar_t *cmd)
{
    std::wstring title = T(L"Вышла FastRevers ", L"FastRevers ") + Wide(g_updLatest) + T(L"", L" is out");
    std::wstring text = T(L"FastRevers установлен через ", L"FastRevers was installed with ") + std::wstring(manager) +
                        T(L". Обновите его командой:\n\n", L". Update it with this command:\n\n") + cmd;
    const TASKDIALOG_BUTTON b[] = {{IDYES, T(L"Скопировать команду", L"Copy the command")},
                                   {IDCANCEL, T(L"Закрыть", L"Close")}};
    if (Ask(title.c_str(), text.c_str(), b, 2, IDYES) == IDYES) SetClipText(cmd);
}

struct DownloadJob {
    std::string version, json;
    std::wstring exe;   // the new FastRevers.exe, extracted
    const wchar_t *error = nullptr;
};

DWORD WINAPI DownloadThread(void *param)
{
    auto *job = (DownloadJob *)param;
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = std::wstring(tmp) + L"FastRevers-update";
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring zip = dir + L"\\" + Wide(kZipName), exe = dir + L"\\FastRevers.exe";
    DeleteFileW(exe.c_str());
    std::string want = upd::JsonString(job->json, kZipName);
    for (auto &c : want) c = (char)tolower((unsigned char)c);
    std::vector<std::wstring> urls;
    for (auto base : upd::kReleaseBases) urls.push_back(std::wstring(base) + L"v" + Wide(job->version) + L"/" + Wide(kZipName));
    upd::Fetched got = upd::Fetched::NoDownload;
    if (want.size() != 64)
        job->error = T(L"В сведениях о версии нет контрольной суммы.", L"The version info has no checksum.");
    else if (!fr_update_signed(job->version.c_str(), kZipName, want.c_str(),
                               upd::JsonString(job->json, std::string(kZipName) + ".sig").c_str()))
        job->error = T(L"Подпись обновления не подтверждена.", L"The signature of the update is not valid.");
#ifdef LS_TEST_UPDATE
    else if (!TestEnv(L"FR_UPDATE_ZIP").empty() && !CopyFileW(TestEnv(L"FR_UPDATE_ZIP").c_str(), zip.c_str(), FALSE))
        job->error = L"test: cannot copy FR_UPDATE_ZIP";
    else if ((got = TestEnv(L"FR_UPDATE_ZIP").empty()   ? upd::DownloadVerified(urls, zip, 32u << 20, want)
                    : upd::Sha256File(zip) == want ? upd::Fetched::Ok
                                                   : upd::Fetched::WrongHash) == upd::Fetched::NoDownload)
#else
    else if ((got = upd::DownloadVerified(urls, zip, 32u << 20, want)) == upd::Fetched::NoDownload)
#endif
        job->error = T(L"Не удалось скачать обновление.", L"Could not download the update.");
    else if (got == upd::Fetched::WrongHash)
        job->error = T(L"Контрольная сумма скачанного архива не совпала.", L"The checksum of the download does not match.");
    else if (!upd::ExtractFromZip(zip, L"FastRevers.exe", dir))
        job->error = T(L"Не удалось распаковать архив.", L"Could not unpack the archive.");
    else
        job->exe = exe;
    DeleteFileW(zip.c_str());
    if (!PostMessageW(g_wnd, WM_LS_DOWNLOADED, 0, (LPARAM)job)) delete job;
    return 0;
}

void UpdateFailed(const wchar_t *why)
{
    if (g_updQuiet) {  // started by itself: the usual pop-up instead of a window; the menu still offers it
        g_updQuiet = false;
        UpdateBalloon();
        return;
    }
    std::wstring text = std::wstring(why) +
                        T(L"\n\nМожно скачать новую версию со страницы выпусков на GitHub.",
                          L"\n\nYou can download the new version from the releases page on GitHub.");
    const TASKDIALOG_BUTTON b[] = {{IDYES, T(L"Открыть страницу", L"Open the page")}, {IDCANCEL, T(L"Закрыть", L"Close")}};
    if (Ask(T(L"FastRevers не обновился", L"FastRevers was not updated"), text.c_str(), b, 2, IDYES) == IDYES)
        OpenReleases();
}

void InstallUpdate()
{
    if (g_updLatest.empty() || g_updBusy) return;
    switch (GetChannel()) {
    case Channel::Store:
        return;
    case Channel::Scoop:
        ShowPackageCommand(L"Scoop", L"scoop update fastrevers");
        return;
    case Channel::Winget:
        ShowPackageCommand(L"winget", L"winget upgrade U-Said.FastRevers");
        return;
    case Channel::Portable:
    case Channel::Installed:
        break;
    }
    g_updBusy = true;
    if (!g_updQuiet)
        Balloon(T(L"Обновление FastRevers", L"Updating FastRevers"),
                T(L"Скачиваю новую версию…", L"Downloading the new version…"));
    auto *job = new DownloadJob{g_updLatest, g_updJson, {}, nullptr};
    if (HANDLE t = CreateThread(nullptr, 0, DownloadThread, job, 0, nullptr)) {
        CloseHandle(t);
    } else {
        delete job;
        g_updBusy = false;
    }
}

// Puts the new exe in place of this one and starts it; this copy then exits. A running exe can be renamed,
// so the old file becomes FastRevers.exe.old and the new copy deletes it.
void OnDownloaded(DownloadJob *job)
{
    g_updBusy = false;
    std::wstring fresh = job->exe;
    const wchar_t *error = job->error;
    delete job;
    if (error) {
        UpdateFailed(error);
        return;
    }
    std::wstring old = g_exe + L".old";
    DeleteFileW(old.c_str());
    if (!MoveFileExW(g_exe.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(fresh.c_str());
        UpdateFailed(T(L"Нет прав на запись в папку программы.", L"The program folder is not writable."));
        return;
    }
    if (!MoveFileExW(fresh.c_str(), g_exe.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        MoveFileExW(old.c_str(), g_exe.c_str(), MOVEFILE_REPLACE_EXISTING);
        UpdateFailed(T(L"Не удалось заменить файл программы.", L"Could not replace the program file."));
        return;
    }
    std::wstring cmd = Quoted(g_exe) + L" --after-update " + std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(g_exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, g_dir.c_str(), &si, &pi)) {
        MoveFileExW(old.c_str(), g_exe.c_str(), MOVEFILE_REPLACE_EXISTING);
        UpdateFailed(T(L"Не удалось запустить новую версию.", L"Could not start the new version."));
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    DestroyWindow(g_wnd);  // the new copy waits for this one to exit before it starts
}

// ------------------------------------------------------------------ settings window
enum : int { IDC_HK = 300, IDC_HK_CLEAR = 310, IDC_SHIFT = 320, IDC_SWITCH, IDC_AUTO, IDC_BACKUNDO, IDC_TWOCAPS,
             IDC_SOUND, IDC_DEFAULTS, IDC_OK, IDC_CANCEL };
const wchar_t kSettingsClass[] = L"FR_Settings";
HFONT g_settingsFont;

// Name of a hotkey as it is shown: "Shift + Pause", "Ctrl + Alt + T"; "None" for 0.
std::wstring HotkeyText(WORD hk)
{
    if (!LOBYTE(hk)) return T(L"Нет", L"None");
    std::wstring s;
    BYTE mods = HIBYTE(hk), vk = LOBYTE(hk);
    if (mods & HOTKEYF_CONTROL) s += L"Ctrl + ";
    if (mods & HOTKEYF_ALT) s += L"Alt + ";
    if (mods & HOTKEYF_SHIFT) s += L"Shift + ";
    switch (vk) {
    case VK_PAUSE: case VK_CANCEL: return s + L"Pause";
    case VK_SCROLL: return s + L"Scroll Lock";
    case VK_SNAPSHOT: return s + L"Print Screen";
    case VK_SPACE: return s + T(L"Пробел", L"Space");
    }
    UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    bool ext = (vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE || vk == VK_DIVIDE ||
               vk == VK_APPS;
    wchar_t name[64] = L"";
    if (!sc || !GetKeyNameTextW((LONG)((sc << 16) | (ext ? 1 << 24 : 0)), name, 64)) swprintf_s(name, L"0x%02X", vk);
    return s + name;
}

// The hotkey for a key pressed with the modifiers held now; Backspace alone gives 0 (none). False: not a hotkey.
bool HotkeyFromKey(WORD vk, WORD *hk)
{
    if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) return false;
    BYTE mods = (Held(VK_SHIFT) ? HOTKEYF_SHIFT : 0) | (Held(VK_CONTROL) ? HOTKEYF_CONTROL : 0) |
                (Held(VK_MENU) ? HOTKEYF_ALT : 0);
    if ((vk == VK_BACK || vk == VK_DELETE) && !mods) {
        *hk = 0;
        return true;
    }
    if (vk == VK_CANCEL) vk = VK_PAUSE;  // Ctrl+Pause
    // a key that types something (a letter, Space, Enter) works only with Ctrl or Alt: otherwise typing breaks
    bool types = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR) != 0 || vk == VK_SPACE || vk == VK_RETURN;
    if (types && !(mods & (HOTKEYF_CONTROL | HOTKEYF_ALT))) {
        MessageBeep(MB_ICONWARNING);
        return false;
    }
    *hk = (WORD)((mods << 8) | vk);
    return true;
}

// The field where a hotkey is pressed. Tab, Enter and Esc keep their dialog meaning; Backspace clears it.
LRESULT CALLBACK HotkeyFieldProc(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR)
{
    switch (msg) {
    case WM_GETDLGCODE:
        if (lp) {
            WPARAM k = ((const MSG *)lp)->wParam;
            if (k == VK_TAB || k == VK_RETURN || k == VK_ESCAPE) return 0;
        }
        return DLGC_WANTALLKEYS;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        WORD hk;
        if (!HotkeyFromKey((WORD)wp, &hk)) return 0;
        SetWindowLongPtrW(w, GWLP_USERDATA, hk);
        SetWindowTextW(w, HotkeyText(hk).c_str());
        return 0;
    }
    case WM_CHAR:
    case WM_SYSCHAR:
    case WM_KEYUP:
    case WM_SYSKEYUP:
        return 0;  // no typing, no menu on Alt
    }
    return DefSubclassProc(w, msg, wp, lp);
}

void HkSet(HWND field, WORD hk)
{
    SetWindowLongPtrW(field, GWLP_USERDATA, hk);
    SetWindowTextW(field, HotkeyText(hk).c_str());
}

WORD HkGet(HWND field) { return (WORD)GetWindowLongPtrW(field, GWLP_USERDATA); }

void SettingsShow(HWND w, const WORD *hk, int sw, bool shift, bool autoFix, bool backUndo, bool twoCaps, bool sound)
{
    for (int i = 0; i < HK_COUNT; i++) HkSet(GetDlgItem(w, IDC_HK + i), hk[i]);
    SendDlgItemMessageW(w, IDC_SWITCH, CB_SETCURSEL, sw, 0);
    CheckDlgButton(w, IDC_SHIFT, shift ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(w, IDC_AUTO, autoFix ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(w, IDC_BACKUNDO, backUndo ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(w, IDC_TWOCAPS, twoCaps ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(w, IDC_SOUND, sound ? BST_CHECKED : BST_UNCHECKED);
}

void SettingsApply(HWND w)
{
    for (int i = 0; i < HK_COUNT; i++) {
        g_hk[i] = HkGet(GetDlgItem(w, IDC_HK + i));
    }
    int sw = (int)SendDlgItemMessageW(w, IDC_SWITCH, CB_GETCURSEL, 0, 0);
    g_switchKey = sw >= 0 && sw < SWK_COUNT ? sw : SWK_NONE;
    g_optShift = IsDlgButtonChecked(w, IDC_SHIFT) == BST_CHECKED;
    g_optAuto = IsDlgButtonChecked(w, IDC_AUTO) == BST_CHECKED;
    g_optBackUndo = IsDlgButtonChecked(w, IDC_BACKUNDO) == BST_CHECKED;
    g_optTwoCaps = IsDlgButtonChecked(w, IDC_TWOCAPS) == BST_CHECKED;
    g_optSound = IsDlgButtonChecked(w, IDC_SOUND) == BST_CHECKED;
    SaveKeyOptions();
    ClearBuf();
}

LRESULT CALLBACK SettingsProc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id >= IDC_HK_CLEAR && id < IDC_HK_CLEAR + HK_COUNT) {
            HkSet(GetDlgItem(w, IDC_HK + id - IDC_HK_CLEAR), 0);
        } else if (id == IDC_DEFAULTS) {
            SettingsShow(w, kHkDefaults, SWK_NONE, true, true, false, true, false);
        } else if (id == IDC_OK || id == IDOK) {
            SettingsApply(w);
            DestroyWindow(w);
        } else if (id == IDC_CANCEL || id == IDCANCEL) {
            DestroyWindow(w);
        }
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        g_settingsWnd = nullptr;
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

// The plain window with standard controls: for screen readers and high contrast (see ShowSettings).
void ShowPlainSettings()
{
    if (g_settingsWnd) {
        SetForegroundWindow(g_settingsWnd);
        return;
    }
    static bool registered;
    if (!registered) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = SettingsProc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
        wc.lpszClassName = kSettingsClass;
        LoadIconMetric(g_inst, MAKEINTRESOURCEW(IDI_LS), LIM_SMALL, &wc.hIconSm);
        LoadIconMetric(g_inst, MAKEINTRESOURCEW(IDI_LS), LIM_LARGE, &wc.hIcon);
        RegisterClassExW(&wc);
        registered = true;
    }
    UINT dpi = GetDpiForSystem();
    auto S = [dpi](int v) { return MulDiv(v, (int)dpi, 96); };
    if (g_settingsFont) DeleteObject(g_settingsFont);
    NONCLIENTMETRICSW ncm{sizeof(ncm)};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi);
    g_settingsFont = CreateFontIndirectW(&ncm.lfMessageFont);

    const int W = 500, pad = 16, rowH = 30;
    RECT rc{0, 0, S(W), S(470)};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, ex = WS_EX_DLGMODALFRAME;
    AdjustWindowRectExForDpi(&rc, style, FALSE, ex, dpi);
    int ww = rc.right - rc.left, wh = rc.bottom - rc.top;
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    HWND w = CreateWindowExW(ex, kSettingsClass, T(L"FastRevers — настройки", L"FastRevers settings"), style,
                             wa.left + (wa.right - wa.left - ww) / 2, wa.top + (wa.bottom - wa.top - wh) / 2, ww, wh,
                             nullptr, nullptr, g_inst, nullptr);
    if (!w) return;
    g_settingsWnd = w;
    g_settingsPlain = true;
    auto ctl = [&](const wchar_t *cls, const wchar_t *text, DWORD st, int x, int y, int cx, int cy, int id) {
        HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | st, S(x), S(y), S(cx), S(cy), w,
                                 (HMENU)(INT_PTR)id, g_inst, nullptr);
        SendMessageW(c, WM_SETFONT, (WPARAM)g_settingsFont, FALSE);
        return c;
    };
    int y = pad;
    ctl(L"BUTTON", T(L"Горячие клавиши", L"Hotkeys"), BS_GROUPBOX, pad - 6, y - 4, W - 2 * pad + 12, 20 + 6 * rowH + 36, 0);
    y += 20;
    const wchar_t *labels[HK_COUNT] = {
        T(L"Исправить последнее слово", L"Fix the last word"),
        T(L"Исправить выделенный текст", L"Fix the selected text"),
        T(L"Сменить регистр выделенного", L"Change the case of the selection"),
        T(L"Транслитерация выделенного", L"Transliterate the selection")};
    for (int i = 0; i < HK_COUNT; i++) {
        ctl(L"STATIC", labels[i], SS_LEFT | SS_CENTERIMAGE, pad + 6, y, 230, 24, 0);
        HWND hk = ctl(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, pad + 240, y, 170, 24, IDC_HK + i);
        SetWindowSubclass(hk, HotkeyFieldProc, 1, 0);
        ctl(L"BUTTON", L"\u00D7", BS_PUSHBUTTON | WS_TABSTOP, pad + 416, y, 28, 24, IDC_HK_CLEAR + i);
        y += rowH;
    }
    ctl(L"BUTTON", T(L"Двойной Shift — исправить последнее слово", L"Double Shift fixes the last word"),
        BS_AUTOCHECKBOX | WS_TABSTOP, pad + 6, y, 420, 24, IDC_SHIFT);
    y += rowH;
    ctl(L"STATIC", T(L"Переключать раскладку клавишей", L"Switch the layout with"), SS_LEFT | SS_CENTERIMAGE, pad + 6,
        y, 230, 24, 0);
    HWND combo = ctl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, pad + 240, y, 204, 200, IDC_SWITCH);
    SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)T(L"только сочетанием Windows", L"the Windows shortcut only"));
    SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)L"Caps Lock");
    SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)T(L"правый Ctrl", L"Right Ctrl"));
    y += rowH + 4;
    ctl(L"STATIC", T(L"Caps Lock: заглавные буквы — Shift+Caps Lock. Крестик убирает сочетание.",
                     L"Caps Lock: capitals with Shift+Caps Lock. The cross removes a hotkey."),
        SS_LEFT, pad + 6, y, W - 2 * pad - 12, 20, 0);
    y += 40;
    ctl(L"BUTTON", T(L"Исправление", L"Fixing"), BS_GROUPBOX, pad - 6, y - 4, W - 2 * pad + 12, 20 + 4 * 26 + 16, 0);
    y += 20;
    ctl(L"BUTTON", T(L"Автопереключение после пробела", L"Auto-switching after Space"), BS_AUTOCHECKBOX | WS_TABSTOP,
        pad + 6, y, 440, 24, IDC_AUTO);
    y += 26;
    ctl(L"BUTTON", T(L"Отменять исправление клавишей Backspace", L"Backspace right after a fix undoes it"),
        BS_AUTOCHECKBOX | WS_TABSTOP, pad + 6, y, 440, 24, IDC_BACKUNDO);
    y += 26;
    ctl(L"BUTTON", T(L"Исправлять ДВе ЗАглавные буквы в начале слова", L"Fix TWo CApitals at the start of a word"),
        BS_AUTOCHECKBOX | WS_TABSTOP, pad + 6, y, 440, 24, IDC_TWOCAPS);
    y += 26;
    ctl(L"BUTTON", T(L"Звук при исправлении", L"Sound on every fix"), BS_AUTOCHECKBOX | WS_TABSTOP, pad + 6, y, 440,
        24, IDC_SOUND);
    y += 26 + 26;
    ctl(L"BUTTON", T(L"По умолчанию", L"Defaults"), BS_PUSHBUTTON | WS_TABSTOP, pad, y, 120, 28, IDC_DEFAULTS);
    ctl(L"BUTTON", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, W - pad - 2 * 104 - 8, y, 104, 28, IDC_OK);
    ctl(L"BUTTON", T(L"Отмена", L"Cancel"), BS_PUSHBUTTON | WS_TABSTOP, W - pad - 104, y, 104, 28, IDC_CANCEL);
    y += 28 + pad;
    // the real height, now that the rows are placed
    rc = {0, 0, S(W), S(y)};
    AdjustWindowRectExForDpi(&rc, style, FALSE, ex, dpi);
    SetWindowPos(w, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER);
    SettingsShow(w, g_hk, g_switchKey, g_optShift, g_optAuto, g_optBackUndo, g_optTwoCaps, g_optSound);
    ShowWindow(w, SW_SHOW);
    SetForegroundWindow(w);
    SetFocus(GetDlgItem(w, IDC_HK));
}

// The settings window itself: core/fr_ui.c decides what is shown and what a click does; here are the window,
// the drawing (rounded rectangles by hand, text by GDI) and the settings.
const wchar_t kBoardClass[] = L"FR_Board";
constexpr UINT_PTR kTimerBoard = 1;

FrUi g_ui;
bool g_uiOpen = false, g_uiTracking = false;
int g_uiStartup = 0;  // "Start with Windows", read once: asking Windows at every drawing would be slow
int g_uiWheel = 0;

std::wstring FromUtf8(const char *s, size_t n)
{
    int k = n ? MultiByteToWideChar(CP_UTF8, 0, s, (int)n, nullptr, 0) : 0;
    std::wstring w(k, L'\0');
    if (k) MultiByteToWideChar(CP_UTF8, 0, s, (int)n, w.data(), k);
    return w;
}

// A picture in memory with the drawing functions of fr_ui.
struct Canvas {
    HDC dc = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ oldBmp = nullptr, oldFont = nullptr;
    uint32_t *px = nullptr;
    int w = 0, h = 0;
    float k = 1;  // real pixels in a logical one
    RECT clip{};
    struct Font { int size, bold; HFONT f; int height; };
    std::vector<Font> fonts;

    bool Size(int nw, int nh, float nk)
    {
        if (dc && nw == w && nh == h && nk == k) return true;
        Free();
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), nw, -nh, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        dc = CreateCompatibleDC(nullptr);
        bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, nullptr, 0);
        if (!dc || !bmp) {
            Free();
            return false;
        }
        oldBmp = SelectObject(dc, bmp);
        oldFont = GetCurrentObject(dc, OBJ_FONT);
        SetBkMode(dc, TRANSPARENT);
        w = nw;
        h = nh;
        k = nk;
        clip = {0, 0, w, h};
        return true;
    }
    void Free()
    {
        if (dc && oldFont) SelectObject(dc, oldFont);
        if (dc && oldBmp) SelectObject(dc, oldBmp);
        for (auto &f : fonts) DeleteObject(f.f);
        fonts.clear();
        if (bmp) DeleteObject(bmp);
        if (dc) DeleteDC(dc);
        dc = nullptr;
        bmp = nullptr;
        oldBmp = oldFont = nullptr;
        px = nullptr;
        w = h = 0;
    }
    const Font &Use(float size, int bold)
    {
        int s = (int)(size * k + 0.5f);
        for (auto &f : fonts)
            if (f.size == s && f.bold == bold) {
                SelectObject(dc, f.f);
                return f;
            }
        HFONT f = CreateFontW(-s, 0, 0, 0, bold ? (size > 30 ? FW_BOLD : FW_SEMIBOLD) : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        SelectObject(dc, f);
        TEXTMETRICW tm{};
        GetTextMetricsW(dc, &tm);
        fonts.push_back({s, bold, f, tm.tmHeight});
        return fonts.back();
    }
};

int Px(float v, float k) { return (int)floorf(v * k + 0.5f); }

void CanvasRect(void *ctx, float fx, float fy, float fw, float fh, float fr, int corners, uint32_t rgb)
{
    Canvas &c = *(Canvas *)ctx;
    int x0 = Px(fx, c.k), y0 = Px(fy, c.k), x1 = Px(fx + fw, c.k), y1 = Px(fy + fh, c.k);
    if (x1 == x0 && fw > 0) x1++;
    if (y1 == y0 && fh > 0) y1++;
    float r = std::min({fr * c.k, (x1 - x0) / 2.f, corners == FR_ROUND_ALL ? (y1 - y0) / 2.f : (float)(y1 - y0)});
    int ax = std::max(x0, (int)c.clip.left), bx = std::min(x1, (int)c.clip.right);
    int ay = std::max(y0, (int)c.clip.top), by = std::min(y1, (int)c.clip.bottom);
    GdiFlush();
    for (int y = ay; y < by; y++) {
        uint32_t *row = c.px + (size_t)y * c.w;
        float cy = y + 0.5f, dy = 0;
        if ((corners & FR_ROUND_TOP) && cy < y0 + r) dy = y0 + r - cy;
        if ((corners & FR_ROUND_BOTTOM) && cy > y1 - r) dy = cy - (y1 - r);
        for (int x = ax; x < bx; x++) {
            float cx = x + 0.5f, dx = cx < x0 + r ? x0 + r - cx : cx > x1 - r ? cx - (x1 - r) : 0;
            if (dy <= 0 || dx <= 0) {
                row[x] = rgb;
                continue;
            }
            float a = r + 0.5f - sqrtf(dx * dx + dy * dy);  // how much of the pixel is inside the corner
            if (a <= 0) continue;
            if (a >= 1) {
                row[x] = rgb;
                continue;
            }
            uint32_t o = row[x], n = 0;
            for (int s = 0; s < 24; s += 8) {
                float p = (float)((o >> s) & 255), q = (float)((rgb >> s) & 255);
                n |= (uint32_t)(p + (q - p) * a + 0.5f) << s;
            }
            row[x] = n;
        }
    }
}

float CanvasWidth(void *ctx, const char *s, float size, int bold)
{
    Canvas &c = *(Canvas *)ctx;
    c.Use(size, bold);
    std::wstring w = FromUtf8(s, strlen(s));
    SIZE z{};
    GetTextExtentPoint32W(c.dc, w.c_str(), (int)w.size(), &z);
    return z.cx / c.k;
}

void CanvasText(void *ctx, float x, float y, const char *s, float size, int bold, uint32_t rgb, int align)
{
    Canvas &c = *(Canvas *)ctx;
    int height = c.Use(size, bold).height;
    std::wstring w = FromUtf8(s, strlen(s));
    SetTextColor(c.dc, RGB(rgb >> 16, (rgb >> 8) & 255, rgb & 255));
    SetTextAlign(c.dc, TA_TOP | (align == FR_ALIGN_CENTER ? TA_CENTER : align == FR_ALIGN_RIGHT ? TA_RIGHT : TA_LEFT));
    TextOutW(c.dc, Px(x, c.k), Px(y, c.k) - height / 2, w.c_str(), (int)w.size());
}

void CanvasClip(void *ctx, float x, float y, float w, float h)
{
    Canvas &c = *(Canvas *)ctx;
    c.clip = {0, 0, c.w, c.h};
    if (w >= 0) {
        RECT r{Px(x, c.k), Px(y, c.k), Px(x + w, c.k), Px(y + h, c.k)};
        if (!IntersectRect(&c.clip, &c.clip, &r)) c.clip = {0, 0, 0, 0};
    }
    HRGN rgn = CreateRectRgnIndirect(&c.clip);
    SelectClipRgn(c.dc, rgn);
    DeleteObject(rgn);
}

Canvas g_canvas;

int UiGet(int o)
{
    switch (o) {
    case FR_AUTO: return g_optAuto;
    case FR_SHIFT: return g_optShift;
    case FR_BACKUNDO: return g_optBackUndo;
    case FR_TWOCAPS: return g_optTwoCaps;
    case FR_SOUND: return g_optSound;
    case FR_START: return g_uiStartup;
    case FR_UPD: return g_updOn == 1;
    case FR_UPDAUTO: return g_updAuto;
    }
    return 0;
}

void UiSet(int o, int on)
{
    switch (o) {
    case FR_AUTO: g_optAuto = on != 0; break;
    case FR_SHIFT: g_optShift = on != 0; break;
    case FR_BACKUNDO: g_optBackUndo = on != 0; break;
    case FR_TWOCAPS: g_optTwoCaps = on != 0; break;
    case FR_SOUND: g_optSound = on != 0; break;
    case FR_START:
        SetStartup(on != 0);
        g_uiStartup = StartupEnabled();
        return;
    case FR_UPD:
        g_updOn = on ? 1 : 0;
        SaveUpdateOptions();
        return;
    case FR_UPDAUTO:
        g_updAuto = on ? 1 : 0;
        SaveUpdateOptions();
        return;
    }
    SaveKeyOptions();
    ClearBuf();
}

void OnCommand(UINT id);

void UiAct(int what)
{
    switch (what) {
    case FR_DO_CHECKNOW: OnCommand(IDM_UPD_NOW); break;
    case FR_DO_OPENEXC: OnCommand(IDM_EXCEPTIONS); break;
    case FR_DO_DONATE: OnCommand(IDM_DONATE); break;
    case FR_DO_PRIVACY: OnCommand(IDM_PRIVACY); break;
    case FR_DO_SITE:
        ShellExecuteW(nullptr, L"open", L"https://fastrevers.com", nullptr, nullptr, SW_SHOWNORMAL);
        break;
    }
}

char *UiExcRead(size_t *len)
{
    std::string data;
    if (!ReadAll(g_exc, data)) return nullptr;
    char *p = (char *)malloc(data.size() + 1);
    if (p) memcpy(p, data.data(), data.size());
    *len = data.size();
    return p;
}

void UiExcWrite(const char *data, size_t len)
{
    std::wstring tmp = g_exc + L".tmp";
    DeleteFileW(tmp.c_str());
    if (Append(tmp, std::string(data, len))) MoveFileExW(tmp.c_str(), g_exc.c_str(), MOVEFILE_REPLACE_EXISTING);
    LoadExceptions();
}

void UiHkName(int i, char *buf, size_t cap)
{
    std::string s = g_hk[i] ? Utf8(HotkeyText(g_hk[i])) : std::string();
    snprintf(buf, cap, "%s", s.c_str());
}

void UiHkClear(int i)
{
    g_hk[i] = 0;
    SaveKeyOptions();
}

int UiSwkGet() { return g_switchKey; }

void UiSwkSet(int v)
{
    g_switchKey = v;
    SaveKeyOptions();
}

void UiDefaults(int)
{
    for (int i = 0; i < HK_COUNT; i++) g_hk[i] = kHkDefaults[i];
    g_switchKey = SWK_NONE;
    SaveKeyOptions();
}

FrHost g_uiHost = {0, 0, 0, LS_VERSION, UiGet, UiSet, UiAct, UiExcRead, UiExcWrite, UiHkName, UiHkClear, UiSwkGet,
                   UiSwkSet, UiDefaults};

void UiPrepare()
{
    unsigned has = FR_HAS_HOTKEYS | 1 << FR_AUTO | 1 << FR_SHIFT | 1 << FR_BACKUNDO | 1 << FR_TWOCAPS | 1 << FR_SOUND |
                   1 << FR_START;
    if (GetChannel() != Channel::Store) has |= FR_HAS_CHECKNOW | 1 << FR_UPD | (SelfUpdating() ? 1 << FR_UPDAUTO : 0);
    BOOL anim = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0);
    g_uiHost.has = has;
    g_uiHost.ru = g_ru;
    g_uiHost.calm = !anim;
}

bool UiPaint(HWND w, HDC to)
{
    RECT r;
    GetClientRect(w, &r);
    float k = GetDpiForWindow(w) / 96.f;
    if (r.right <= 0 || r.bottom <= 0 || !g_canvas.Size(r.right, r.bottom, k)) return false;
    FrDraw d = {&g_canvas, CanvasRect, CanvasText, CanvasWidth, CanvasClip};
    bool moving = fr_ui_draw(&g_ui, &d, r.right / k, r.bottom / k, (double)GetTickCount64()) != 0;
    GdiFlush();
    BitBlt(to, 0, 0, r.right, r.bottom, g_canvas.dc, 0, 0, SRCCOPY);
    return moving;
}

LRESULT CALLBACK BoardProc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    auto redraw = [w] { InvalidateRect(w, nullptr, FALSE); };
    auto pos = [w](LPARAM l) {
        float k = GetDpiForWindow(w) / 96.f;
        return std::pair<float, float>((short)LOWORD(l) / k, (short)HIWORD(l) / k);
    };
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        bool moving = UiPaint(w, dc);
        EndPaint(w, &ps);
        if (moving) SetTimer(w, kTimerBoard, 15, nullptr);
        else KillTimer(w, kTimerBoard);
        return 0;
    }
    case WM_TIMER:
        redraw();
        return 0;
    case WM_SIZE:
        redraw();
        return 0;
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)lp;
        SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        redraw();
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        auto p = pos(lp);
        SetFocus(w);
        fr_ui_click(&g_ui, p.first, p.second);
        redraw();
        return 0;
    }
    case WM_MOUSEMOVE: {
        auto p = pos(lp);
        if (!g_uiTracking) {
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, w, 0};
            g_uiTracking = TrackMouseEvent(&t) != 0;
        }
        if (fr_ui_hover(&g_ui, p.first, p.second)) redraw();
        return 0;
    }
    case WM_MOUSELEAVE:
        g_uiTracking = false;
        if (fr_ui_hover(&g_ui, -1, -1)) redraw();
        return 0;
    case WM_MOUSEWHEEL:
        fr_ui_wheel(&g_ui, -GET_WHEEL_DELTA_WPARAM(wp) * 56.f / WHEEL_DELTA);
        redraw();
        return 0;
    case WM_SYSKEYDOWN:
        if (g_ui.recording < 0) break;  // Alt+F4 and the like
        [[fallthrough]];
    case WM_KEYDOWN: {
        bool ctrl = Held(VK_CONTROL), shift = Held(VK_SHIFT);
        int key = -1;
        if (g_ui.recording >= 0 && wp != VK_ESCAPE && !(wp == VK_TAB && !ctrl && !Held(VK_MENU))) {
            WORD hk;
            if (HotkeyFromKey((WORD)wp, &hk)) {
                g_hk[g_ui.recording] = hk;
                SaveKeyOptions();
                fr_ui_recorded(&g_ui);
                redraw();
            }
            return 0;
        }
        switch (wp) {
        case VK_TAB: key = shift ? FR_KEY_BACKTAB : FR_KEY_TAB; break;
        case VK_RETURN: key = FR_KEY_ENTER; break;
        case VK_SPACE: key = FR_KEY_SPACE; break;
        case VK_ESCAPE: key = FR_KEY_ESC; break;
        case VK_UP: key = FR_KEY_UP; break;
        case VK_DOWN: key = FR_KEY_DOWN; break;
        case VK_LEFT: key = FR_KEY_LEFT; break;
        case VK_RIGHT: key = FR_KEY_RIGHT; break;
        case VK_BACK: key = FR_KEY_BACKSPACE; break;
        case 'V':
        case VK_INSERT:
            if ((wp == 'V' ? ctrl : shift) && OpenClipboard(w)) {
                if (HANDLE h = GetClipboardData(CF_UNICODETEXT))
                    if (auto *t = (const wchar_t *)GlobalLock(h)) {
                        std::wstring s(t, wcsnlen(t, 200));
                        std::replace_if(s.begin(), s.end(), [](wchar_t c) { return c < L' '; }, L' ');
                        fr_ui_text(&g_ui, Utf8(s).c_str());
                        GlobalUnlock(h);
                    }
                CloseClipboard();
                redraw();
            }
            break;
        }
        if (key < 0) break;
        if (fr_ui_key(&g_ui, key)) DestroyWindow(w);
        else redraw();
        return 0;
    }
    case WM_CHAR:
        if (wp > L' ') {  // Space, Enter and Backspace came as keys
            static wchar_t high;
            std::wstring s;
            if (IS_HIGH_SURROGATE(wp)) {
                high = (wchar_t)wp;
                return 0;
            }
            if (IS_LOW_SURROGATE(wp)) s += high;
            s += (wchar_t)wp;
            fr_ui_text(&g_ui, Utf8(s).c_str());
            redraw();
        }
        return 0;
    case WM_KILLFOCUS:
        g_ui.recording = -1;
        redraw();
        return 0;
    case WM_CLOSE:
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        g_settingsWnd = nullptr;
        g_uiOpen = g_uiTracking = false;
        fr_ui_close(&g_ui);
        g_canvas.Free();
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

// exceptions.txt was changed (by Notepad or by learning): the open window shows it.
void SettingsReload()
{
    if (!g_uiOpen) return;
    fr_ui_reload(&g_ui);
    InvalidateRect(g_settingsWnd, nullptr, FALSE);
}

void ShowSettings()
{
    if (g_settingsWnd) {
        if (IsIconic(g_settingsWnd)) ShowWindow(g_settingsWnd, SW_RESTORE);
        SetForegroundWindow(g_settingsWnd);
        return;
    }
    g_settingsPlain = false;
    BOOL reader = FALSE;
    HIGHCONTRASTW hc{sizeof(hc)};
    SystemParametersInfoW(SPI_GETSCREENREADER, 0, &reader, 0);
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0);
    if (reader || (hc.dwFlags & HCF_HIGHCONTRASTON)) {  // a drawn window says nothing to a screen reader
        ShowPlainSettings();
        return;
    }
    static bool registered;
    if (!registered) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = BoardProc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kBoardClass;
        LoadIconMetric(g_inst, MAKEINTRESOURCEW(IDI_LS), LIM_SMALL, &wc.hIconSm);
        LoadIconMetric(g_inst, MAKEINTRESOURCEW(IDI_LS), LIM_LARGE, &wc.hIcon);
        RegisterClassExW(&wc);
        registered = true;
    }
    UiPrepare();
    g_uiStartup = StartupEnabled();
    fr_ui_open(&g_ui, &g_uiHost, FR_TAB_FIX, (double)GetTickCount64());
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    POINT pt;
    GetCursorPos(&pt);  // on the screen where the menu was opened
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    HWND w = CreateWindowExW(0, kBoardClass, T(L"FastRevers — настройки", L"FastRevers settings"), style, mi.rcWork.left,
                             mi.rcWork.top, 100, 100, nullptr, nullptr, g_inst, nullptr);
    if (!w) {
        fr_ui_close(&g_ui);
        return;
    }
    g_settingsWnd = w;
    g_uiOpen = true;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(w, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    COLORREF bar = RGB(0x18, 0x18, 0x1a);
    DwmSetWindowAttribute(w, 35 /* DWMWA_CAPTION_COLOR, Windows 11 */, &bar, sizeof(bar));
    UINT dpi = GetDpiForWindow(w);
    RECT rc{0, 0, MulDiv(FR_UI_W, dpi, 96), MulDiv(FR_UI_H, dpi, 96)};
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi);
    int ww = std::min(rc.right - rc.left, mi.rcWork.right - mi.rcWork.left);
    int wh = std::min(rc.bottom - rc.top, mi.rcWork.bottom - mi.rcWork.top);  // a low screen: the page scrolls
    SetWindowPos(w, nullptr, mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - ww) / 2,
                 mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - wh) / 2, ww, wh, SWP_NOZORDER);
    ShowWindow(w, SW_SHOW);
    SetForegroundWindow(w);
    SetFocus(w);
}

// FastRevers.exe --render-settings <folder> [scale]: pictures of every page, for checks (nothing is read or saved).
int RenderSettings(const std::wstring &dir, float k)
{
    int bad = 0;
    for (int i = 0; i < HK_COUNT; i++) g_hk[i] = kHkDefaults[i];
    g_updOn = 1;
    g_uiStartup = 1;
    UiPrepare();
    g_uiHost.has |= FR_HAS_CHECKNOW | 1 << FR_UPD | 1 << FR_UPDAUTO;
    g_uiHost.calm = 0;
    g_uiHost.exc_read = [](size_t *n) -> char * {
        static const char text[] = "nginx\nвпн\nkubectl\nгуглдок\n@code\n";
        char *p = (char *)malloc(sizeof(text));
        if (p) memcpy(p, text, sizeof(text));
        *n = sizeof(text) - 1;
        return p;
    };
    for (int lang = 0; lang < 2; lang++)
        for (int tab = 0; tab <= FR_TAB_COUNT; tab++) {  // the last picture: the board in motion
            g_ru = lang == 0;
            g_uiHost.ru = g_ru;
            Canvas c;
            if (!c.Size((int)(FR_UI_W * k), (int)(FR_UI_H * k), k)) return 1;
            FrDraw d = {&c, CanvasRect, CanvasText, CanvasWidth, CanvasClip};
            fr_ui_open(&g_ui, &g_uiHost, tab % FR_TAB_COUNT, 0);
            for (double t : {0.0, 700.0, 910.0, tab == FR_TAB_COUNT ? 1100.0 : 3000.0})
                fr_ui_draw(&g_ui, &d, c.w / k, c.h / k, t);
            fr_ui_close(&g_ui);
            GdiFlush();
            BITMAPFILEHEADER fh{0x4D42, (DWORD)(54 + c.w * c.h * 4), 0, 0, 54};
            BITMAPINFOHEADER bh{sizeof(BITMAPINFOHEADER), c.w, -c.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
            std::string out((const char *)&fh, sizeof(fh));
            out.append((const char *)&bh, sizeof(bh));
            out.append((const char *)c.px, (size_t)c.w * c.h * 4);
            std::wstring path = dir + (lang ? L"\\settings-en-" : L"\\settings-ru-") + std::to_wstring(tab) + L".bmp";
            DeleteFileW(path.c_str());
            if (!Append(path, out)) bad++;
            c.Free();
        }
    return bad;
}

// ------------------------------------------------------------------ tray
void TrayAdd()
{
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_wnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    g_nid.uCallbackMessage = WM_TRAY;
    if (!g_nid.hIcon) LoadIconMetric(g_inst, MAKEINTRESOURCEW(IDI_LS), LIM_SMALL, &g_nid.hIcon);
    wcscpy_s(g_nid.szTip, L"FastRevers " TEXT(LS_VERSION));
    Shell_NotifyIconW(NIM_ADD, &g_nid);
    g_nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &g_nid);
}

void Balloon(const wchar_t *title, const wchar_t *text)
{
    static HICON big;
    if (!big) LoadIconMetric(g_inst, MAKEINTRESOURCEW(IDI_LS), LIM_LARGE, &big);
    NOTIFYICONDATAW n = g_nid;
    n.uFlags = NIF_INFO;
    wcsncpy_s(n.szInfoTitle, title, _TRUNCATE);  // wcscpy_s would end the program on a too long text
    wcsncpy_s(n.szInfo, text, _TRUNCATE);
    n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
    n.hBalloonIcon = big;
    Shell_NotifyIconW(NIM_MODIFY, &n);
    g_balloonUpdate = false;
}

// Context menus follow the dark theme (uxtheme exports these by ordinal since Windows 10 1809).
void UpdateMenuTheme(bool first)
{
    static HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using SetMode = int(WINAPI *)(int);
    using Void = void(WINAPI *)();
    using RtlGetVersionFn = LONG(WINAPI *)(OSVERSIONINFOW *);
    OSVERSIONINFOW v{sizeof(v)};
    auto rtl = (RtlGetVersionFn)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    if (!ux || !rtl || rtl(&v) != 0 || v.dwBuildNumber < 17763) return;
    if (first) {
        if (auto setMode = (SetMode)GetProcAddress(ux, MAKEINTRESOURCEA(135))) setMode(1);  // allow dark
    } else if (auto refresh = (Void)GetProcAddress(ux, MAKEINTRESOURCEA(104))) {
        refresh();
    }
    if (auto flush = (Void)GetProcAddress(ux, MAKEINTRESOURCEA(136))) flush();
}

void OnCommand(UINT id)
{
    switch (id) {
    case IDM_AUTO:
        g_optAuto = !g_optAuto;
        WriteOption(L"Auto", g_optAuto);
        break;
    case IDM_SHIFT:
        g_optShift = !g_optShift;
        WriteOption(L"DoubleShift", g_optShift);
        break;
    case IDM_STARTUP:
        SetStartup(!StartupEnabled());
        break;
    case IDM_EXCEPTIONS:
        EnsureExceptionsFile();
        ShellExecuteW(nullptr, L"open", L"notepad.exe", Quoted(g_exc).c_str(), nullptr, SW_SHOWNORMAL);
        break;
    case IDM_RELOAD:
        LoadExceptions();
        break;
    case IDM_DONATE:
        ShellExecuteW(nullptr, L"open", TEXT(LS_DONATE_URL), nullptr, nullptr, SW_SHOWNORMAL);
        break;
    case IDM_PRIVACY:
        ShellExecuteW(nullptr, L"open", TEXT(LS_PRIVACY_URL), nullptr, nullptr, SW_SHOWNORMAL);
        break;
    case IDM_UPD_CHECK:
        g_updOn = g_updOn == 1 ? 0 : 1;
        SaveUpdateOptions();
        break;
    case IDM_UPD_NOW:
        StartCheck(true);
        break;
    case IDM_UPD_INSTALL:
        g_updPending = g_updQuiet = false;
        InstallUpdate();
        break;
    case IDM_UPD_AUTO:
        g_updAuto = !g_updAuto;
        SaveUpdateOptions();
        break;
    case IDM_SETTINGS:
        ShowSettings();
        break;
    case IDM_EXIT:
        DestroyWindow(g_wnd);
        return;
    }
    if (g_uiOpen) {  // the open window shows what was changed in the menu
        g_uiStartup = StartupEnabled();
        InvalidateRect(g_settingsWnd, nullptr, FALSE);
    }
}

void ShowMenu()
{
    HMENU m = CreatePopupMenu();
    auto add = [&](UINT id, const wchar_t *text, bool checked) {
        AppendMenuW(m, MF_STRING | (checked ? MF_CHECKED : 0), id, text);
    };
    AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"FastRevers " TEXT(LS_VERSION));  // installed version, always first
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    const bool updates = GetChannel() != Channel::Store;  // the Store updates its package itself
    if (updates && !g_updLatest.empty()) {
        std::wstring item = T(L"Обновить до ", L"Update to ") + Wide(g_updLatest) + L"…";
        add(IDM_UPD_INSTALL, item.c_str(), false);
        SetMenuDefaultItem(m, IDM_UPD_INSTALL, FALSE);
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    }
    add(IDM_AUTO, T(L"Автопереключение", L"Auto-switching"), g_optAuto);
    add(IDM_SHIFT, T(L"Двойной Shift — исправить", L"Double Shift to fix"), g_optShift);
    add(IDM_STARTUP, T(L"Запускать вместе с Windows", L"Start with Windows"), StartupEnabled());
    add(IDM_SETTINGS, T(L"Настройки…", L"Settings…"), false);
    add(IDM_EXCEPTIONS, T(L"Исключения…", L"Exceptions…"), false);
    add(IDM_RELOAD, T(L"Перечитать исключения", L"Reload exceptions"), false);
    if (updates) {
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        add(IDM_UPD_CHECK, T(L"Проверять обновления", L"Check for updates"), g_updOn == 1);
        if (SelfUpdating()) {  // Scoop and winget update FastRevers themselves
            add(IDM_UPD_AUTO, T(L"Устанавливать обновления автоматически", L"Install updates automatically"),
                g_updAuto && g_updOn == 1);
            if (g_updOn != 1) EnableMenuItem(m, IDM_UPD_AUTO, MF_BYCOMMAND | MF_GRAYED);
        }
        add(IDM_UPD_NOW, T(L"Проверить сейчас", L"Check now"), false);
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    add(IDM_PRIVACY, T(L"Конфиденциальность…", L"Privacy…"), false);
    add(IDM_DONATE, T(L"Поддержать проект…", L"Support the project…"), false);
    add(IDM_EXIT, T(L"Выход", L"Exit"), false);
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_wnd);
    UINT align = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    UINT cmd = (UINT)TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | align,
                                      pt.x, pt.y, g_wnd, nullptr);
    PostMessageW(g_wnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    OnCommand(cmd);
}

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (g_taskbarCreated && msg == g_taskbarCreated) {  // Explorer restarted
        TrayAdd();
        return 0;
    }
    switch (msg) {
    case WM_TRAY:
        switch (LOWORD(lp)) {
        case WM_CONTEXTMENU:
        case NIN_SELECT:
        case NIN_KEYSELECT:
            ShowMenu();
            break;
        case NIN_BALLOONUSERCLICK:
            if (g_balloonUpdate) InstallUpdate();
            break;
        }
        return 0;
    case WM_LS_CHECKED:
        OnChecked((CheckJob *)lp);
        return 0;
    case WM_LS_DOWNLOADED:
        OnDownloaded((DownloadJob *)lp);
        return 0;
    case WM_LS_RUN:
        RunActions();
        return 0;
#if defined(LS_TEST_COMMANDS) || defined(LS_TEST_UPDATE)  // local test builds: a script picks menu items
    case WM_COMMAND:
        OnCommand(LOWORD(wp));
        return 0;
#endif
    case WM_LS_HELLO:
        Balloon(T(L"FastRevers уже запущен", L"FastRevers is already running"),
                T(L"Значок FastRevers — в области уведомлений, у часов.",
                  L"The FastRevers icon is in the notification area."));
        return 0;
    case WM_TIMER:
        if (wp == kTimerExceptions) {
            FILETIME t = FileTime(g_exc);
            if (CompareFileTime(&t, &g_excTime) != 0) LoadExceptions();
        } else if (wp == kTimerUpdate) {
            OnUpdateTimer();
        } else if (wp == kTimerConsent) {
            KillTimer(h, kTimerConsent);
            if (g_updOn < 0) AskConsent();
        }
        return 0;
    case WM_SETTINGCHANGE:
        if (lp && wcscmp((const wchar_t *)lp, L"ImmersiveColorSet") == 0) UpdateMenuTheme(false);
        break;
    case WM_DESTROY:
        KillTimer(h, kTimerExceptions);
        KillTimer(h, kTimerUpdate);
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// ------------------------------------------------------------------ installer: FastRevers-Setup.exe
// The installer is FastRevers.exe itself under the name FastRevers-Setup.exe (or run with --install), so the
// installed and the portable program are always the very same build. It installs for the current user only,
// with no administrator rights: %LOCALAPPDATA%\Programs\FastRevers, a Start menu shortcut, an entry in
// Settings > Apps (HKCU ...\Uninstall\FastRevers) and, if ticked, start with Windows. Settings stay next to the
// exe, as in the portable copy. --quiet (or /S) installs or uninstalls with no windows (for winget).
#ifndef LS_TEST_UPDATE
const wchar_t kUninstKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FastRevers";
const wchar_t kInstallFolder[] = L"FastRevers";
const wchar_t kShortcutName[] = L"FastRevers.lnk";
#else  // the update test build installs next to nothing of the real program
const wchar_t kUninstKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FastRevers-Test";
const wchar_t kInstallFolder[] = L"FastRevers-Test";
const wchar_t kShortcutName[] = L"FastRevers Test.lnk";
#endif

std::wstring KnownDir(REFKNOWNFOLDERID id)
{
    std::wstring dir;
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p))) dir = p;
    CoTaskMemFree(p);
    return dir;
}

std::wstring InstallDir()
{
    static std::wstring dir = KnownDir(FOLDERID_UserProgramFiles) + L"\\" + kInstallFolder;
    return dir;
}

std::wstring OwnExe()
{
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, ARRAYSIZE(buf));
    return std::wstring(buf, n);
}

std::wstring FolderOf(const std::wstring &path) { return path.substr(0, path.find_last_of(L"\\/")); }

// Closes the running FastRevers (any copy); returns the path of its exe, or "" when none was running.
std::wstring CloseRunning()
{
    HWND w = FindWindowW(kWndClass, nullptr);
    DWORD pid = 0;
    if (!w || !GetWindowThreadProcessId(w, &pid)) return {};
    std::wstring exe;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid)) {
        wchar_t path[MAX_PATH * 4];
        DWORD n = ARRAYSIZE(path);
        if (QueryFullProcessImageNameW(p, 0, path, &n)) exe.assign(path, n);
        PostMessageW(w, WM_CLOSE, 0, 0);
        WaitForSingleObject(p, 5000);
        CloseHandle(p);
    }
    return exe;
}

// The path the Run value starts, without quotes; "" when there is none.
std::wstring RunTarget()
{
    wchar_t value[MAX_PATH * 4];
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunName, RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS)
        return {};
    std::wstring v = value;
    if (!v.empty() && v[0] == L'"') v = v.substr(1, v.find(L'"', 1) - 1);
    return v;
}

void SetRegString(HKEY k, const wchar_t *name, const std::wstring &v)
{
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
}

void SetRegDword(HKEY k, const wchar_t *name, DWORD v) { RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE *)&v, 4); }

bool HasUninstallEntry()
{
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kUninstKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
    RegCloseKey(k);
    return true;
}

// The entry in Settings > Apps. Rewritten at every start of the installed copy, so it shows the version that
// the program updated itself to.
void WriteUninstallEntry(const std::wstring &exe)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) !=
        ERROR_SUCCESS)
        return;
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    GetFileAttributesExW(exe.c_str(), GetFileExInfoStandard, &fa);
    SetRegString(k, L"DisplayName", L"FastRevers");
    SetRegString(k, L"DisplayVersion", TEXT(LS_VERSION));
    SetRegString(k, L"Publisher", L"U-Said");
    SetRegString(k, L"DisplayIcon", exe);
    SetRegString(k, L"InstallLocation", FolderOf(exe));
    SetRegString(k, L"UninstallString", Quoted(exe) + L" --uninstall");
    SetRegString(k, L"QuietUninstallString", Quoted(exe) + L" --uninstall --quiet");
    SetRegString(k, L"URLInfoAbout", L"https://fastrevers.com");
    SetRegString(k, L"HelpLink", L"https://github.com/U-Said/FastRevers");
    SetRegDword(k, L"NoModify", 1);
    SetRegDword(k, L"NoRepair", 1);
    SetRegDword(k, L"EstimatedSize", (fa.nFileSizeLow + 1023) / 1024);
    RegCloseKey(k);
}

bool MakeShortcut(const std::wstring &exe, const std::wstring &lnk)
{
    Microsoft::WRL::ComPtr<IShellLinkW> link;
    Microsoft::WRL::ComPtr<IPersistFile> file;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) return false;
    link->SetPath(exe.c_str());
    link->SetWorkingDirectory(FolderOf(exe).c_str());
    link->SetDescription(T(L"Исправляет раскладку клавиатуры", L"Fixes the keyboard layout"));
    link->SetIconLocation(exe.c_str(), 0);
    return SUCCEEDED(link.As(&file)) && SUCCEEDED(file->Save(lnk.c_str(), TRUE));
}

// A window with our own buttons and a check box; returns the button pressed, *checked gets the box.
int AskCheck(const wchar_t *title, const std::wstring &text, const wchar_t *check, BOOL *checked,
             const TASKDIALOG_BUTTON *buttons, UINT count, int def)
{
    TASKDIALOGCONFIG c{sizeof(c)};
    c.hInstance = g_inst;
    c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | (*checked ? TDF_VERIFICATION_FLAG_CHECKED : 0);
    c.pszWindowTitle = L"FastRevers";
    c.pszMainIcon = MAKEINTRESOURCEW(IDI_LS);
    c.pszMainInstruction = title;
    c.pszContent = text.c_str();
    c.pszVerificationText = check;
    c.cButtons = count;
    c.pButtons = buttons;
    c.nDefaultButton = def;
    int pressed = IDCANCEL;
    if (FAILED(TaskDialogIndirect(&c, &pressed, nullptr, checked))) return IDCANCEL;
    return pressed;
}

int Fail(bool quiet, const wchar_t *text)
{
    if (!quiet) MessageBoxW(nullptr, text, L"FastRevers", MB_ICONERROR);
    return 1;
}

int RunSetup(bool quiet)
{
    const std::wstring self = OwnExe(), dir = InstallDir(), target = dir + L"\\FastRevers.exe";
    if (_wcsicmp(self.c_str(), target.c_str()) == 0) return 0;  // already the installed copy
    const bool again = HasUninstallEntry();
    const std::wstring runWas = RunTarget();
    // Ticked by default in the window: a layout fixer is useful from the first login. A silent install (winget)
    // asks nothing, so start with Windows stays as it was.
    BOOL startup = quiet ? !runWas.empty() : TRUE;
    if (!quiet) {
        std::wstring text = T(L"Папка: ", L"Folder: ") + dir + L"\n\n" +
                            T(L"Только для вас, права администратора не нужны. Удалить можно в «Параметры» → "
                              L"«Приложения». Портативная версия (FastRevers-Windows.zip) работает и без установки.",
                              L"For you only, no administrator rights needed. Remove it in Settings > Apps. The "
                              L"portable version (FastRevers-Windows.zip) works without installing.");
        const TASKDIALOG_BUTTON b[] = {{IDOK, again ? T(L"Переустановить", L"Reinstall") : T(L"Установить", L"Install")},
                                       {IDCANCEL, T(L"Отмена", L"Cancel")}};
        if (AskCheck(T(L"Установить FastRevers " TEXT(LS_VERSION) L"?", L"Install FastRevers " TEXT(LS_VERSION) L"?"),
                     text, T(L"Запускать вместе с Windows", L"Start with Windows"), &startup, b, 2, IDOK) != IDOK)
            return 2;
    }
    const std::wstring wasRunning = CloseRunning();
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    bool copied = false;
    for (int i = 0; i < 20 && !(copied = CopyFileW(self.c_str(), target.c_str(), FALSE) != 0); i++) Sleep(250);
    if (!copied)
        return Fail(quiet, T(L"Не удалось скопировать FastRevers.exe в папку программы.",
                             L"Could not copy FastRevers.exe to the program folder."));
    DeleteFileW((target + L".old").c_str());
    // Settings of the copy used so far (the one that was running, or the one that starts with Windows) come along,
    // unless the installed copy already has its own.
    for (const std::wstring &from : {wasRunning, runWas}) {
        if (from.empty() || _wcsicmp(FolderOf(from).c_str(), dir.c_str()) == 0) continue;
        for (const wchar_t *f : {L"\\FastRevers.ini", L"\\exceptions.txt"})
            if (!Exists(dir + f)) CopyFileW((FolderOf(from) + f).c_str(), (dir + f).c_str(), TRUE);
    }
    if (startup) {
        std::wstring v = Quoted(target);
        RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunName, REG_SZ, v.c_str(), (DWORD)((v.size() + 1) * 2));
        // Turned off in Task Manager > Startup: only the user's own tick in the window undoes that.
        if (!quiet) RegDeleteKeyValueW(HKEY_CURRENT_USER, kApprovedKey, kRunName);
    } else if (_wcsicmp(runWas.c_str(), target.c_str()) == 0) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunName);
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    MakeShortcut(target, KnownDir(FOLDERID_Programs) + L"\\" + kShortcutName);
    WriteUninstallEntry(target);
    if (quiet) return 0;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    std::wstring cmd = Quoted(target);
    if (CreateProcessW(target.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return 0;
}

int RunUninstall(bool quiet)
{
    const std::wstring self = OwnExe(), dir = InstallDir(), target = dir + L"\\FastRevers.exe";
    BOOL wipe = FALSE;  // settings and exceptions stay unless the user ticks the box
    if (!quiet) {
        std::wstring text = T(L"Программа, ярлык в «Пуске» и автозапуск будут удалены. Если оставить настройки и "
                              L"исключения, они останутся в папке ",
                              L"The program, its Start menu shortcut and start with Windows are removed. Settings and "
                              L"exceptions you keep stay in ") + dir + L".";
        const TASKDIALOG_BUTTON b[] = {{IDOK, T(L"Удалить", L"Remove")}, {IDCANCEL, T(L"Отмена", L"Cancel")}};
        if (AskCheck(T(L"Удалить FastRevers?", L"Remove FastRevers?"), text,
                     T(L"Удалить также настройки и исключения", L"Also delete settings and exceptions"), &wipe, b, 2,
                     IDCANCEL) != IDOK)
            return 2;
    }
    CloseRunning();
    if (_wcsicmp(FolderOf(RunTarget()).c_str(), dir.c_str()) == 0) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunName);
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kApprovedKey, kRunName);
    }
    DeleteFileW((KnownDir(FOLDERID_Programs) + L"\\" + kShortcutName).c_str());
    RegDeleteTreeW(HKEY_CURRENT_USER, kUninstKey);
    // A running exe cannot be deleted, but it can be moved: this copy goes to the temporary folder (the same
    // disk), which Windows cleans by itself; an earlier leftover is deleted now.
    wchar_t tmp[MAX_PATH + 1];
    std::wstring temp(tmp, GetTempPathW(ARRAYSIZE(tmp), tmp));
    DeleteFileW((temp + L"FastRevers-uninstall.exe").c_str());
    if (_wcsicmp(self.c_str(), target.c_str()) == 0)
        MoveFileExW(self.c_str(), (temp + L"FastRevers-uninstall.exe").c_str(), MOVEFILE_REPLACE_EXISTING);
    else
        DeleteFileW(target.c_str());
    DeleteFileW((target + L".old").c_str());
    if (wipe) {
        DeleteFileW((dir + L"\\FastRevers.ini").c_str());
        DeleteFileW((dir + L"\\exceptions.txt").c_str());
    }
    RemoveDirectoryW(dir.c_str());  // only when nothing is left in it
    if (!quiet) MessageBoxW(nullptr, T(L"FastRevers удалён.", L"FastRevers has been removed."), L"FastRevers", MB_ICONINFORMATION);
    return 0;
}

bool HasArg(int argc, LPWSTR *argv, const wchar_t *a)
{
    for (int i = 1; argv && i < argc; i++)
        if (_wcsicmp(argv[i], a) == 0) return true;
    return false;
}

// FastRevers-Setup.exe, FastRevers-Setup-arm64.exe, or any name with "setup" in it (a browser may add " (1)").
bool IsSetupName()
{
    std::wstring name = OwnExe();
    name = name.substr(name.find_last_of(L"\\/") + 1);
    for (auto &c : name) c = (wchar_t)towlower(c);
    return name.find(L"setup") != std::wstring::npos;
}

// ------------------------------------------------------------------ self-test: FastRevers.exe --selftest report.txt
std::vector<Key> KeysFor(const std::wstring &text, HKL hkl)
{
    std::vector<Key> keys;
    for (wchar_t c : text) {
        if (c == L' ') {
            keys.push_back({VK_SPACE, 0x39, false, false});
            continue;
        }
        SHORT r = VkKeyScanExW(c, hkl);
        if (r == -1) continue;
        WORD vk = LOBYTE(r);
        keys.push_back({vk, (WORD)MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, hkl), (HIBYTE(r) & 1) != 0, false});
    }
    return keys;
}

int SelfTest(const wchar_t *path)
{
    static char report[32768];
    int fails = ls_selftest(report, (int)sizeof report);
    std::string out = "== detector ==\n";
    out += report;
    out += "== layouts (" + std::string(sizeof(void *) == 8 ? "64" : "32") + "-bit) ==\n";
    // A layout of the language from the Windows list, else loaded for the test only (and unloaded after).
    std::vector<HKL> loaded;
    auto layoutOf = [&](WORD lang, const wchar_t *klid) -> HKL {
        HKL list[64];
        int n = LayoutList(list, 64);
        for (int i = 0; i < n; i++)
            if (Lang(list[i]) == lang) return list[i];
        HKL h = LoadKeyboardLayoutW(klid, KLF_NOTELLSHELL);
        if (h) loaded.push_back(h);
        return h;
    };
    struct Case {
        const wchar_t *typed;
        bool inEn;
        const wchar_t *expect;
        int fix;  // expected auto-fix decision, -1 = not checked
    };
    static const Case ruCases[] = {
        {L"ghbdtn", true, L"привет", 1},          {L"Ghbdtn? vbh!", true, L"Привет, мир!", -1},
        {L"cgfcb,j", true, L"спасибо", 1},        {L"[jhjij", true, L"хорошо", 1},
        {L"hello", true, L"руддщ", 0},            {L"руддщ", false, L"hello", 1},
        {L"Руддщб цщкдв", false, L"Hello, world", -1}, {L"привет", false, L"ghbdtn", 0},
    };
    static const Case ukCases[] = {
        {L"ghbdsn", true, L"привіт", 1},          {L"lzre.", true, L"дякую", 1},
        {L"rhf]yf", true, L"країна", 1},          {L"Ghbdsn? cdsn!", true, L"Привіт, світ!", -1},
        {L"hello", true, L"руддщ", 0},            {L"руддщ", false, L"hello", 1},
        {L"сьогодні", false, L"cmjujlys", 0},     {L"їжак", false, L"];fr", 0},
    };
    static const Case heCases[] = {
        {L"akuo", true, L"שלום", 1},              {L"njac", true, L"מחשב", 1},
        {L",usv", true, L"תודה", 1},              {L"hello", true, L"יקךךם", 0},
        {L"יקךךם", false, L"hello", 1},           {L"שלום", false, L"akuo", 0},
        {L"ג'ירפה", false, L"dwhrpv", 0},         {L"akuo ngkl", true, L"שלום מעלך", -1},
    };
    struct Pair {
        const char *name;
        WORD lang;
        const wchar_t *klid;
        const Case *cases;
        size_t count;
    };
    const Pair pairs[] = {{"Russian", kLangRu, L"00000419", ruCases, sizeof ruCases / sizeof ruCases[0]},
                          {"Ukrainian", kLangUk, L"00000422", ukCases, sizeof ukCases / sizeof ukCases[0]},
                          {"Hebrew", kLangHe, L"0000040D", heCases, sizeof heCases / sizeof heCases[0]}};
    HKL en = layoutOf(kLangEn, L"00000409");
    for (const Pair &pair : pairs) {
        HKL ru = layoutOf(pair.lang, pair.klid);
        out += std::string("-- English / ") + pair.name + "\n";
        if (!en || !ru) {
            out += std::string("FAIL no English or ") + pair.name + " layout\n";
            fails++;
            continue;
        }
        std::wstring me, mr;
        BuildMap(en, ru, me, mr);
        out += "map " + Utf8(me) + "\n    " + Utf8(mr) + "\n";
        for (size_t i = 0; i < pair.count; i++) {
            const Case &c = pair.cases[i];
            std::vector<Key> keys = KeysFor(c.typed, c.inEn ? en : ru);
            std::wstring same = Render(keys, c.inEn ? en : ru), other = Render(keys, c.inEn ? ru : en);
            std::wstring mapped = MapText(c.typed, en, ru, c.inEn);
            bool ok = same == c.typed && other == c.expect && mapped == c.expect;
            int fix = -1;
            if (c.fix >= 0) {
                const std::wstring &e = c.inEn ? same : other, &r = c.inEn ? other : same;
                fix = ls_should_switch_lang((const ls_char *)e.data(), (int)e.size(), (const ls_char *)r.data(),
                                            (int)r.size(), c.inEn, CoreLang(ru));
                ok = ok && fix == c.fix;
            }
            if (!ok) fails++;
            out += (ok ? "ok   " : "FAIL ") + Utf8(c.typed) + " -> keys " + Utf8(other) + ", text " + Utf8(mapped) +
                   (fix < 0 ? "" : fix ? ", switch" : ", keep") + "\n";
        }
    }
    for (HKL h : loaded) UnloadKeyboardLayout(h);
    out += std::to_string(fails) + " failed\n";
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD put;
        WriteFile(h, out.data(), (DWORD)out.size(), &put, nullptr);
        CloseHandle(h);
    }
    return fails;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int)
{
    g_inst = inst;
    g_ru = DetectRussianUi();
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc >= 3 && wcscmp(argv[1], L"--selftest") == 0) return SelfTest(argv[2]);
    if (argv && argc >= 3 && wcscmp(argv[1], L"--render-settings") == 0)
        return RenderSettings(argv[2], argc >= 4 ? (float)_wtof(argv[3]) : 1.f);
    const bool quiet = HasArg(argc, argv, L"--quiet") || HasArg(argc, argv, L"/S");
    if (HasArg(argc, argv, L"--uninstall")) return RunUninstall(quiet);
    if (HasArg(argc, argv, L"--install") || IsSetupName()) return RunSetup(quiet);
    if (argv && argc >= 3 && wcscmp(argv[1], L"--after-update") == 0) {  // the previous version replaced itself
        if (HANDLE prev = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)_wtoi(argv[2]))) {
            WaitForSingleObject(prev, 15000);
            CloseHandle(prev);
        }
        g_justUpdated = true;
    }
    g_startTick = GetTickCount64();

    HANDLE mutex = CreateMutexW(nullptr, FALSE, kMutex);  // same name as in LS 2.0.x: one copy of either
    if (GetLastError() == ERROR_ALREADY_EXISTS && !RetireOldName()) {
        if (HWND w = FindWindowW(kWndClass, nullptr)) PostMessageW(w, WM_LS_HELLO, 0, 0);
        return 0;
    }

    // An input hook must answer fast even when the PC is busy: no efficiency mode, a bit higher priority.
    PROCESS_POWER_THROTTLING_STATE pt{PROCESS_POWER_THROTTLING_CURRENT_VERSION,
                                      PROCESS_POWER_THROTTLING_EXECUTION_SPEED, 0};
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pt, sizeof(pt));
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);

    InitPaths();
    if (g_justUpdated) {
        std::wstring old = g_exe + L".old";
        for (int i = 0; i < 20 && Exists(old) && !DeleteFileW(old.c_str()); i++) Sleep(250);
    }
    // The version it may have updated itself to; a portable copy unzipped into the same folder gets no entry.
    if (GetChannel() == Channel::Installed && HasUninstallEntry()) WriteUninstallEntry(g_exe);
    LoadUpdateOptions();
    g_optAuto = ReadOption(L"Auto", 1);
    g_optShift = ReadOption(L"DoubleShift", 1);
    LoadKeyOptions();
    LoadExceptions();
    g_caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
    UpdateMenuTheme(true);

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_LS));
    wc.lpszClassName = kWndClass;
    RegisterClassExW(&wc);
    g_wnd = CreateWindowExW(0, kWndClass, L"FastRevers", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilterEx(g_wnd, g_taskbarCreated, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(g_wnd, WM_LS_HELLO, MSGFLT_ALLOW, nullptr);
    TrayAdd();
#ifndef LS_TEST_UPDATE
    if (!g_packaged) {  // older portable versions have nothing to hand over to the Store package
        WarnScriptVersion();
        AdoptOldStartup();
    }
#endif

#ifndef LS_TEST_UPDATE
    g_kbd = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardProc, inst, 0);
    g_mouse = SetWindowsHookExW(WH_MOUSE_LL, MouseProc, inst, 0);
#else
    g_kbd = (HHOOK)1;  // no hook in the update test: the real FastRevers keeps working next to it
#endif
    if (!g_kbd) {
        MessageBoxW(nullptr, T(L"Не удалось перехватывать клавиатуру.", L"Could not hook the keyboard."),
                    L"FastRevers", MB_ICONERROR);
        return 1;
    }
    SetTimer(g_wnd, kTimerExceptions, 2000, nullptr);
    if (GetChannel() != Channel::Store) {
#ifndef LS_TEST_UPDATE
        SetTimer(g_wnd, kTimerUpdate, 2 * 60 * 1000, nullptr);
#else
        SetTimer(g_wnd, kTimerUpdate, 3000, nullptr);
#endif
        if (g_updOn < 0) SetTimer(g_wnd, kTimerConsent, 4000, nullptr);  // asked once, a moment after start
    }

    HKL en, ru;
    FindLayouts(nullptr, &en, &ru);
    if (g_justUpdated) {
        Balloon(T(L"FastRevers обновлён", L"FastRevers is updated"),
                T(L"Установлена версия " TEXT(LS_VERSION) L".", L"Version " TEXT(LS_VERSION) L" is installed."));
    } else if (!en || !ru) {
        Balloon(T(L"FastRevers: нужны две раскладки", L"FastRevers needs two layouts"),
                T(L"Добавьте в Windows раскладку «Английская (США)» и «Русская», «Украинская» или «Иврит».",
                  L"Add the English (US) and the Russian, Ukrainian or Hebrew keyboard layouts in Windows settings."));
    } else if (g_closedOld || g_adoptedFiles || g_adoptedStartup) {
        std::wstring old = g_oldExe ? g_oldExe : L"LiteSwitcher.exe";
        std::wstring text = T(L"Раньше программа называлась ", L"The program used to be called ");
        text += old.substr(0, old.size() - 4) + L". ";
        if (g_adoptedFiles) text += T(L"Настройки и исключения перенесены. ", L"Settings and exceptions were moved over. ");
        if (g_adoptedStartup) text += T(L"Автозапуск перенесён. ", L"Start with Windows was moved over. ");
        text += T(L"Старый файл ", L"You can delete the old file ") + old + T(L" можно удалить.", L".");
        Balloon(T(L"Теперь это FastRevers", L"This is FastRevers now"), text.c_str());
        WriteOption(L"Welcomed", true);
    } else if (!ReadOption(L"Welcomed", 0)) {
        Balloon(T(L"FastRevers работает", L"FastRevers is running"),
                T(L"Пробел исправляет слово, набранное не в той раскладке; двойной Shift или Pause — вручную. "
                  L"Отменённые исправления запоминаются в exceptions.txt на этом ПК. Набранный текст никуда не отправляется.",
                  L"Space fixes a word typed in the wrong layout; double Shift or Pause fixes it by hand. "
                  L"Undone fixes are remembered in exceptions.txt on this PC. Nothing you type is sent anywhere."));
        WriteOption(L"Welcomed", true);
    }

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (g_settingsWnd && g_settingsPlain && IsDialogMessageW(g_settingsWnd, &m)) continue;  // Tab, Enter and Esc in the settings
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
#ifndef LS_TEST_UPDATE
    UnhookWindowsHookEx(g_kbd);
    if (g_mouse) UnhookWindowsHookEx(g_mouse);
#endif
    CloseHandle(mutex);
    return 0;
}
