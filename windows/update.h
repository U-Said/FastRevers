// FastRevers for Windows: the pieces of the update check that touch the network and files.
// The check itself (when, what to show) is in main.cpp. Nothing here sends anything about the user:
// a plain GET with the User-Agent "FastRevers", no cookies, no identifiers.
#pragma once
#include <string>
#include <vector>

namespace upd {

// Where the latest version number is published (only after a release is marked "latest" on GitHub).
constexpr const wchar_t *kVersionUrl = L"https://fastrevers.com/version.json";
// Release files: our own site first, GitHub if the site fails or gives a file with a wrong SHA-256.
// Both keep them as <base>v<version>/<file name>.
constexpr const wchar_t *kReleaseBases[] = {L"https://dl.fastrevers.com/",
                                            L"https://github.com/U-Said/FastRevers/releases/download/"};

// GET over HTTPS (redirects followed). Returns false on any error; body is capped at maxBytes.
bool Get(const std::wstring &url, std::string &body, size_t maxBytes);
// Downloads url into the file path. Returns false on any error.
bool Download(const std::wstring &url, const std::wstring &path, size_t maxBytes);
// SHA-256 of a file, lowercase hex; empty on error.
std::string Sha256File(const std::wstring &path);
enum class Fetched { Ok, NoDownload, WrongHash };
// Tries the addresses in order until one gives a file with this SHA-256 (lowercase hex). On failure no file is left;
// WrongHash if at least one address gave a file, but a wrong one.
Fetched DownloadVerified(const std::vector<std::wstring> &urls, const std::wstring &path, size_t maxBytes,
                         const std::string &sha256);
// Extracts one file from a zip archive into dir with the tar.exe that ships with Windows 10 1803+.
bool ExtractFromZip(const std::wstring &zip, const std::wstring &name, const std::wstring &dir);

// version.json: {"version":"2.6.2","files":{"FastRevers-Windows.zip":"<sha256>",...},
//                "signatures":{"FastRevers-Windows.zip.sig":"<Ed25519, see core/fr_verify.h>",...}}
std::string JsonString(const std::string &json, const std::string &key);
// Compares "x.y.z" numbers: <0, 0, >0.
int CompareVersions(const std::string &a, const std::string &b);

}  // namespace upd
