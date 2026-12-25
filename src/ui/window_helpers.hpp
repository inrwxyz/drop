#pragma once

#include "net/downloader.hpp"
#include "ui/renderer.hpp"

#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <string>

namespace drop {

inline constexpr wchar_t kWndClassName[] = L"DropNativePopupWnd";
inline constexpr UINT_PTR kAnimTimerId = 1;
inline constexpr UINT_PTR kVlcPollTimerId = 2;
inline constexpr UINT_PTR kForceKeepTimerId = 3;
inline constexpr UINT kAnimIntervalMs = 16;
inline constexpr UINT kVlcPollIntervalMs = 2200;
inline constexpr uint64_t kCheckpointIntervalBytes = 512 * 1024;

inline std::wstring GetSettingsFilePath() {
    return (std::filesystem::path(Downloader::GetAppDataDirectory()) / L"settings.ini").wstring();
}

inline std::wstring GetResumeMetaFilePath() {
    return (std::filesystem::path(Downloader::GetStagingDirectory()) / L"active_resume.meta").wstring();
}

inline std::wstring ReadClipboardString(HWND hwnd) {
    if (!OpenClipboard(hwnd)) return {};
    std::wstring res;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (hData) {
        const wchar_t* text = static_cast<const wchar_t*>(GlobalLock(hData));
        if (text) {
            res = text;
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    res.erase(std::remove_if(res.begin(), res.end(), [](wchar_t c) { return c == L'\r' || c == L'\n'; }), res.end());
    auto first = res.find_first_not_of(L" \t");
    if (first == std::wstring::npos) return {};
    auto last = res.find_last_not_of(L" \t");
    return res.substr(first, last - first + 1);
}

inline void WriteClipboardString(HWND hwnd, const std::wstring& text) {
    if (text.empty() || !OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* dst = GlobalLock(hMem);
        if (dst) {
            memcpy(dst, text.c_str(), bytes);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        } else {
            GlobalFree(hMem);
        }
    }
    CloseClipboard();
}

inline bool LooksLikeUrl(const std::wstring& s) {
    if (s.size() < 7) return false;
    auto starts = [&](const wchar_t* pfx) {
        size_t n = wcslen(pfx);
        return s.size() >= n && _wcsnicmp(s.c_str(), pfx, n) == 0;
    };
    return starts(L"http://") || starts(L"https://");
}

inline std::wstring StripOuterQuotes(std::wstring s) {
    auto first = s.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return {};
    auto last = s.find_last_not_of(L" \t\r\n");
    s = s.substr(first, last - first + 1);
    if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') {
        s = s.substr(1, s.size() - 2);
    }
    return s;
}

inline bool IsClickableTarget(HitTarget t) {
    return t != HitTarget::None && t != HitTarget::DragArea &&
           t != HitTarget::UrlInput && t != HitTarget::SubQueryInput;
}

} // namespace drop
