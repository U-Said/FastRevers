// See update.h.
#include "update.h"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <cstdio>

namespace upd {
namespace {

struct Handle {
    HINTERNET h = nullptr;
    ~Handle()
    {
        if (h) WinHttpCloseHandle(h);
    }
};

// Calls sink(data, n) for each piece of the body; false on any error or a status other than 200.
template <class Sink> bool Fetch(const std::wstring &url, size_t maxBytes, Sink sink)
{
    URL_COMPONENTS u{sizeof(u)};
    wchar_t host[256], path[2048];
    u.lpszHostName = host;
    u.dwHostNameLength = 256;
    u.lpszUrlPath = path;
    u.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) return false;
    Handle s, c, r;
    // Only the program name: no version, no system, nothing that tells one user from another.
    s.h = WinHttpOpen(L"FastRevers", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                      WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s.h) return false;
    WinHttpSetTimeouts(s.h, 10000, 10000, 15000, 30000);
    DWORD noCookies = WINHTTP_DISABLE_COOKIES;
    c.h = WinHttpConnect(s.h, host, u.nPort, 0);
    if (!c.h) return false;
    r.h = WinHttpOpenRequest(c.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                             WINHTTP_FLAG_SECURE);
    if (!r.h) return false;
    WinHttpSetOption(r.h, WINHTTP_OPTION_DISABLE_FEATURE, &noCookies, sizeof(noCookies));
    if (!WinHttpSendRequest(r.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(r.h, nullptr))
        return false;
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                             &status, &size, WINHTTP_NO_HEADER_INDEX) ||
        status != 200)
        return false;
    size_t total = 0;
    std::vector<char> buf(64 * 1024);
    for (;;) {
        DWORD avail = 0, got = 0;
        if (!WinHttpQueryDataAvailable(r.h, &avail)) return false;
        if (!avail) return true;
        if (avail > buf.size()) avail = (DWORD)buf.size();
        if (!WinHttpReadData(r.h, buf.data(), avail, &got)) return false;
        if (!got) return true;
        total += got;
        if (total > maxBytes || !sink(buf.data(), got)) return false;
    }
}

}  // namespace

bool Get(const std::wstring &url, std::string &body, size_t maxBytes)
{
    body.clear();
    return Fetch(url, maxBytes, [&](const char *d, DWORD n) {
        body.append(d, n);
        return true;
    });
}

bool Download(const std::wstring &url, const std::wstring &path, size_t maxBytes)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    bool ok = Fetch(url, maxBytes, [&](const char *d, DWORD n) {
        DWORD put = 0;
        return WriteFile(f, d, n, &put, nullptr) && put == n;
    });
    CloseHandle(f);
    if (!ok) DeleteFileW(path.c_str());
    return ok;
}

std::string Sha256File(const std::wstring &path)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::string hex;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
        BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        std::vector<unsigned char> buf(64 * 1024);
        DWORD got = 0;
        bool ok = true;
        while (ReadFile(f, buf.data(), (DWORD)buf.size(), &got, nullptr) && got)
            if (BCryptHashData(hash, buf.data(), got, 0) != 0) ok = false;
        unsigned char out[32];
        if (ok && BCryptFinishHash(hash, out, sizeof(out), 0) == 0) {
            char two[3];
            for (unsigned char b : out) {
                snprintf(two, sizeof(two), "%02x", b);
                hex += two;
            }
        }
    }
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(f);
    return hex;
}

Fetched DownloadVerified(const std::vector<std::wstring> &urls, const std::wstring &path, size_t maxBytes,
                         const std::string &sha256)
{
    Fetched result = Fetched::NoDownload;
    for (const auto &url : urls) {
        if (!Download(url, path, maxBytes)) continue;
        if (Sha256File(path) == sha256) return Fetched::Ok;
        DeleteFileW(path.c_str());
        result = Fetched::WrongHash;
    }
    return result;
}

bool ExtractFromZip(const std::wstring &zip, const std::wstring &name, const std::wstring &dir)
{
    wchar_t sys[MAX_PATH];
    if (!GetSystemDirectoryW(sys, MAX_PATH)) return false;
    std::wstring tar = std::wstring(sys) + L"\\tar.exe";
    std::wstring cmd = L"\"" + tar + L"\" -xf \"" + zip + L"\" -C \"" + dir + L"\" \"" + name + L"\"";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(tar.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si,
                        &pi))
        return false;
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0 && GetFileAttributesW((dir + L"\\" + name).c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::string JsonString(const std::string &json, const std::string &key)
{
    size_t k = json.find("\"" + key + "\"");
    if (k == std::string::npos) return {};
    size_t colon = json.find(':', k + key.size() + 2);
    if (colon == std::string::npos) return {};
    size_t a = json.find('"', colon);
    if (a == std::string::npos) return {};
    size_t b = json.find('"', a + 1);
    if (b == std::string::npos) return {};
    std::string v = json.substr(a + 1, b - a - 1);
    for (char ch : v)  // only version numbers and hex hashes are expected
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F') || ch == '.'))
            return {};
    return v;
}

int CompareVersions(const std::string &a, const std::string &b)
{
    int x[3]{}, y[3]{};
    sscanf_s(a.c_str(), "%d.%d.%d", &x[0], &x[1], &x[2]);
    sscanf_s(b.c_str(), "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; i++)
        if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}

}  // namespace upd
