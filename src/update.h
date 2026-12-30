// Asks GitHub, once per game start, which release of this mod is the newest. That one request is all: it says nothing about the player,
// nothing is downloaded, and check = 0 in options.ini turns it off. Without a clear answer there is no news.
#pragma once
#include <windows.h>
#include <winhttp.h>

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#ifndef UPDATE_HOST  // the tests ask a server of their own
#define UPDATE_HOST L"api.github.com"
#define UPDATE_PORT 443
#define UPDATE_FLAGS WINHTTP_FLAG_SECURE
#define UPDATE_PATH L"/repos/relevant3131/shorter-skirts/releases/latest"
#endif

namespace update {
// "v1.0.3" is {1, 0, 3}. Empty for a name with no version in it, like "release".
inline std::vector<uint32_t> version(const std::string& s) {
    std::vector<uint32_t> v;
    size_t i = !s.empty() && (s[0] == 'v' || s[0] == 'V');
    for (;; ++i) {
        const size_t from = i;
        uint32_t n = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9' && i - from < 6) n = n * 10 + uint32_t(s[i++] - '0');
        if (i == from) return {};
        v.push_back(n);
        if (i == s.size()) break;
        if (s[i] != '.' || v.size() == 4) return {};
    }
    if (v.size() < 2) return {};
    while (v.size() < 4) v.push_back(0);
    return v;
}
inline std::string text(const std::vector<uint32_t>& v) {  // 1.0.3
    std::string s;
    for (size_t i = 0; i < v.size() && (i < 3 || v[i]); ++i) s += (i ? "." : "") + std::to_string(v[i]);
    return s;
}
// The newer version in GitHub's answer, or "".
inline std::string newer(const std::string& answer, const char* mine) {
    size_t a = answer.find("\"tag_name\"");
    if (a == answer.npos) return "";
    a = answer.find_first_not_of(" \t\r\n:", a + 10);
    if (a == answer.npos || answer[a] != '"') return "";
    const size_t b = answer.find('"', a + 1);
    if (b == answer.npos) return "";
    const auto theirs = version(answer.substr(a + 1, b - a - 1)), own = version(mine);
    return !theirs.empty() && !own.empty() && theirs > own ? text(theirs) : "";
}

// GitHub's answer, or "". It takes some seconds at most, or as long as Windows needs to give up.
inline std::string ask() {
    wchar_t path[MAX_PATH + 16];  // Windows' own, not a mod loader of that name in the game's folder
    const UINT n = GetSystemDirectoryW(path, MAX_PATH);
    if (!n || n >= MAX_PATH) return "";
    const HMODULE m = LoadLibraryW((std::wstring(path, n) + L"\\winhttp.dll").c_str());
    if (!m) return "";
#define GET(f) const auto f##_ = reinterpret_cast<decltype(&f)>(reinterpret_cast<void*>(GetProcAddress(m, #f)))
    GET(WinHttpOpen); GET(WinHttpSetTimeouts); GET(WinHttpConnect); GET(WinHttpOpenRequest); GET(WinHttpSetOption); GET(WinHttpSendRequest);
    GET(WinHttpReceiveResponse); GET(WinHttpQueryHeaders); GET(WinHttpReadData); GET(WinHttpCloseHandle);
#undef GET
    std::string out;
    if (WinHttpOpen_ && WinHttpSetTimeouts_ && WinHttpConnect_ && WinHttpOpenRequest_ && WinHttpSetOption_ && WinHttpSendRequest_ && WinHttpReceiveResponse_ &&
        WinHttpQueryHeaders_ && WinHttpReadData_ && WinHttpCloseHandle_) {
        const HINTERNET s = WinHttpOpen_(L"ShorterSkirts", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
        const HINTERNET c = s && WinHttpSetTimeouts_(s, 5000, 5000, 5000, 5000) ? WinHttpConnect_(s, UPDATE_HOST, UPDATE_PORT, 0) : nullptr;
        const HINTERNET r = c ? WinHttpOpenRequest_(c, L"GET", UPDATE_PATH, nullptr, nullptr, nullptr, UPDATE_FLAGS) : nullptr;
        DWORD off = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION, code = 0, size = sizeof code;
        if (r && WinHttpSetOption_(r, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off) && WinHttpSendRequest_(r, nullptr, 0, nullptr, 0, 0, 0) &&
            WinHttpReceiveResponse_(r, nullptr) && WinHttpQueryHeaders_(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size, nullptr) && code == 200) {
            char b[4096];
            for (DWORD got = 0; out.size() < 262144 && WinHttpReadData_(r, b, sizeof b, &got) && got;) out.append(b, got);
        }
        for (const HINTERNET h : {r, c, s}) if (h) WinHttpCloseHandle_(h);
    }
    FreeLibrary(m);
    return out;
}
}  // namespace update
