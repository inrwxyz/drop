#include "ui/window.hpp"
#include "core/theme.hpp"
#include "core/utf.hpp"
#include "resource.hpp"
#include "security/scanner.hpp"
#include "ui/window_helpers.hpp"

#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

namespace drop {

DropWindow::~DropWindow() {
    closing_.store(true);
    downloader_.Cancel();
    zipInspector_.StopStreamProxy();
    if (scanThread_.joinable()) scanThread_.join();
    if (subDlThread_.joinable()) subDlThread_.join();
    if (vlcPollThread_.joinable()) vlcPollThread_.join();
    if (vlcApplyThread_.joinable()) vlcApplyThread_.join();
}

bool DropWindow::Create(HINSTANCE hInstance) {
    hInstance_ = hInstance;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_DROP_ICON));
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWndClassName;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    UINT sysDpi = GetDpiForSystem();
    dpi_ = static_cast<float>(sysDpi > 0 ? sysDpi : 96);
    int winW = DipToPx(static_cast<float>(kDownloadWidthDip));
    int winH = DipToPx(static_cast<float>(kDownloadHeightDip));

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = work.left + ((work.right - work.left) - winW) / 2;
    int y = work.top + ((work.bottom - work.top) - winH) / 2;

    hwnd_ = CreateWindowExW(
        WS_EX_ACCEPTFILES,
        kWndClassName,
        L"Drop",
        WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU,
        x, y, winW, winH,
        nullptr, nullptr, hInstance, this
    );
    if (!hwnd_) return false;

    UINT wDpi = GetDpiForWindow(hwnd_);
    if (wDpi > 0) {
        dpi_ = static_cast<float>(wDpi);
        int scaledW = DipToPx(static_cast<float>(kDownloadWidthDip));
        int scaledH = DipToPx(static_cast<float>(kDownloadHeightDip));
        if (scaledW != winW || scaledH != winH) {
            x = work.left + ((work.right - work.left) - scaledW) / 2;
            y = work.top + ((work.bottom - work.top) - scaledH) / 2;
            SetWindowPos(hwnd_, nullptr, x, y, scaledW, scaledH, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }

    LoadPersistedState();
    UpdateThemePalette();
    ApplyWindowCornerAndTheme();

    if (!renderer_.Initialize(hwnd_, dpi_)) return false;
    renderer_.SetPalette(ThemeManager::GetPalette(
        state_.themeOverride == 1 ? true : (state_.themeOverride == 2 ? false : ThemeManager::IsSystemDarkMode())));

    RefreshVlcEnvironmentStatusAsync();
    UpdateAnimationTimer();
    UpdateVlcPollTimer();
    return true;
}

void DropWindow::Show(int nCmdShow) {
    if (!hwnd_) return;
    ShowWindow(hwnd_, nCmdShow);
    UpdateWindow(hwnd_);
}

void DropWindow::OpenStartupArgument(const wchar_t* cmdLine) {
    if (!cmdLine || !*cmdLine) return;
    std::wstring arg = StripOuterQuotes(cmdLine);
    if (arg.empty()) return;

    if (LooksLikeUrl(arg)) {
        state_.appMode = AppMode::Download;
        state_.urlText = arg;
        TriggerLinkCheck(false);
        return;
    }

    std::error_code ec;
    if (std::filesystem::exists(arg, ec)) {
        if (IsSubtitleFileExtension(arg)) {
            state_.appMode = AppMode::Subtitles;
            if (subEngine_.LoadFromFile(arg)) {
                state_.onlineSubs.clear();
                state_.subScrollOffset = 0;
                state_.subHasLoaded = true;
                state_.subHasBangla = subEngine_.HasBangla();
                state_.subCueCount = subEngine_.CueCount();
                state_.subTranslatedCount = subEngine_.TranslatedCount();
                state_.subLoadedLabel = std::filesystem::path(arg).filename().wstring();
                state_.subStatusText = L"Loaded local subtitle";
                if (state_.subTargetBangla && !state_.subHasBangla) TriggerBanglaTranslation(true);
            }
            RequestRedraw();
        } else {
            state_.appMode = AppMode::Subtitles;
            AttachVideoSource(arg, false, true);
        }
    }
}

void DropWindow::UpdateThemePalette() {
    bool isDark = (state_.themeOverride == 1)
        ? true
        : ((state_.themeOverride == 2) ? false : ThemeManager::IsSystemDarkMode());
    renderer_.SetPalette(ThemeManager::GetPalette(isDark));
}

void DropWindow::ApplyWindowCornerAndTheme() {
    if (!hwnd_) return;
    int cornerPref = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
    BOOL useDark = (state_.themeOverride == 1)
        ? TRUE
        : ((state_.themeOverride == 2) ? FALSE : (ThemeManager::IsSystemDarkMode() ? TRUE : FALSE));
    DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDark, sizeof(useDark));
}

void DropWindow::RequestRedraw() {
    UpdateAnimationTimer();
    UpdateVlcPollTimer();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

bool DropWindow::NeedsAnimation() const {
    if (IsIconic(hwnd_)) return false;
    if (state_.settingsOverlayOpen || state_.zipOverlayOpen) return false;
    if (state_.appMode == AppMode::Subtitles) {
        return state_.subSearching || state_.subTranslating;
    }
    if (state_.waveOpacity > 0.005f) return true;
    return state_.stage == AppStage::Checking ||
           state_.stage == AppStage::Downloading ||
           state_.stage == AppStage::Paused ||
           state_.stage == AppStage::Scanning ||
           state_.stage == AppStage::Clean;
}

void DropWindow::UpdateAnimationTimer() {
    if (!hwnd_) return;
    bool want = NeedsAnimation();
    if (want && !animTimerActive_) {
        lastAnimTickMs_ = GetTickCount64();
        SetTimer(hwnd_, kAnimTimerId, kAnimIntervalMs, nullptr);
        animTimerActive_ = true;
    } else if (!want && animTimerActive_) {
        KillTimer(hwnd_, kAnimTimerId);
        animTimerActive_ = false;
    }
}

void DropWindow::StepAnimation() {
    ULONGLONG now = GetTickCount64();
    float dt = (lastAnimTickMs_ > 0 && now >= lastAnimTickMs_)
        ? static_cast<float>(now - lastAnimTickMs_) / 1000.0f
        : (1.0f / 60.0f);
    lastAnimTickMs_ = now;
    dt = std::clamp(dt, 0.001f, 0.05f);

    state_.timeSec += dt;
    state_.shimmerPhase = std::fmod(state_.shimmerPhase + dt * 0.85f, 1.0f);
    state_.scanPhase = std::fmod(state_.scanPhase + dt * 0.65f, 1.0f);

    float targetProg = 0.0f;
    float targetWave = 0.0f;
    if (state_.appMode == AppMode::Download && !state_.settingsOverlayOpen && !state_.zipOverlayOpen) {
        if (state_.stage == AppStage::Downloading || state_.stage == AppStage::Paused) {
            targetProg = (state_.progress.totalBytes > 0)
                ? std::clamp(static_cast<float>(state_.progress.downloadedBytes) / static_cast<float>(state_.progress.totalBytes), 0.0f, 1.0f)
                : 0.35f;
            targetWave = (state_.stage == AppStage::Downloading) ? 1.0f : 0.55f;
        } else if (state_.stage == AppStage::Scanning || state_.stage == AppStage::Clean) {
            targetProg = 1.0f;
            targetWave = (state_.stage == AppStage::Scanning) ? 0.65f : 0.38f;
        }
    }

    float progAlpha = std::min(1.0f, dt * 8.0f);
    float waveAlpha = std::min(1.0f, dt * 6.0f);
    state_.visualProgress += (targetProg - state_.visualProgress) * progAlpha;
    state_.waveOpacity += (targetWave - state_.waveOpacity) * waveAlpha;
    if (targetWave == 0.0f && state_.waveOpacity < 0.005f) state_.waveOpacity = 0.0f;

    UpdateAnimationTimer();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void DropWindow::UpdateVlcPollTimer() {
    if (!hwnd_) return;
    bool want = !IsIconic(hwnd_) && (state_.appMode == AppMode::Subtitles || state_.settingsOverlayOpen);
    if (want && !vlcPollTimerActive_) {
        SetTimer(hwnd_, kVlcPollTimerId, kVlcPollIntervalMs, nullptr);
        vlcPollTimerActive_ = true;
    } else if (!want && vlcPollTimerActive_) {
        KillTimer(hwnd_, kVlcPollTimerId);
        vlcPollTimerActive_ = false;
    }
}

void DropWindow::UpdateFolderDisplayName() {
    std::filesystem::path p(downloadDir_);
    std::wstring name = p.filename().wstring();
    if (name.empty()) name = downloadDir_;
    if (name.empty()) name = L"Downloads";
    state_.downloadFolderName = name;
}

void DropWindow::SaveSettings() const {
    std::ofstream ofs(GetSettingsFilePath(), std::ios::binary | std::ios::trunc);
    if (!ofs) return;
    ofs << "downloadDir=" << WideToUtf8(downloadDir_) << "\n";
    ofs << "lastUrl=" << WideToUtf8(state_.urlText) << "\n";
    ofs << "subTargetBangla=" << (state_.subTargetBangla ? 1 : 0) << "\n";
    ofs << "themeOverride=" << state_.themeOverride << "\n";
    ofs << "safeMode=" << (state_.safeMode ? 1 : 0) << "\n";
}

void DropWindow::SaveResumeMeta(const DownloadResumeInfo& info) const {
    if (info.stagingPath.empty()) return;
    std::ofstream ofs(GetResumeMetaFilePath(), std::ios::binary | std::ios::trunc);
    if (!ofs) return;
    ofs << "url=" << WideToUtf8(state_.urlText) << "\n";
    ofs << "finalUrl=" << WideToUtf8(state_.linkInfo.finalUrl) << "\n";
    ofs << "fileName=" << WideToUtf8(state_.linkInfo.fileName) << "\n";
    ofs << "mode=" << (state_.mode == DownloadMode::Chunk ? 1 : 0) << "\n";
    ofs << "safeMode=" << (state_.safeMode ? 1 : 0) << "\n";
    ofs << "supportsRanges=" << (state_.linkInfo.supportsRanges ? 1 : 0) << "\n";
    ofs << "canRangeResume=" << (info.canRangeResume ? 1 : 0) << "\n";
    ofs << "stagingPath=" << WideToUtf8(info.stagingPath) << "\n";
    ofs << "totalBytes=" << info.totalBytes << "\n";
    ofs << "downloadedBytes=" << info.downloadedBytes << "\n";
    ofs << "numChunks=" << info.numChunks << "\n";
    for (int i = 0; i < info.numChunks && i < kMaxChunks; ++i) {
        ofs << "chunk" << i << "=" << info.chunks[i].start << "," << info.chunks[i].end << "," << info.chunks[i].received << "\n";
    }
}

void DropWindow::ClearResumeMeta() const {
    DeleteFileW(GetResumeMetaFilePath().c_str());
}

void DropWindow::LoadPersistedState() {
    downloadDir_ = SecurityScanner::GetDownloadsFolder();
    std::wstring savedUrl;

    {
        std::ifstream ifs(GetSettingsFilePath(), std::ios::binary);
        std::string line;
        while (std::getline(ifs, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            try {
                if (k == "downloadDir" && !v.empty()) {
                    std::wstring dir = Utf8ToWide(v);
                    std::error_code ec;
                    if (std::filesystem::exists(dir, ec)) downloadDir_ = dir;
                } else if (k == "lastUrl" && !v.empty()) {
                    savedUrl = Utf8ToWide(v);
                } else if (k == "subTargetBangla") {
                    state_.subTargetBangla = (std::stoi(v) != 0);
                } else if (k == "themeOverride") {
                    state_.themeOverride = std::clamp(std::stoi(v), 0, 2);
                } else if (k == "safeMode") {
                    state_.safeMode = (std::stoi(v) != 0);
                }
            } catch (...) {}
        }
    }
    UpdateFolderDisplayName();

    std::ifstream mfs(GetResumeMetaFilePath(), std::ios::binary);
    if (mfs) {
        LinkInfo info{};
        DownloadResumeInfo resume{};
        DownloadMode mode = DownloadMode::Chunk;
        bool safeMode = true;
        std::wstring url;
        std::string line;
        while (std::getline(mfs, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            try {
                if (k == "url") url = Utf8ToWide(v);
                else if (k == "finalUrl") info.finalUrl = Utf8ToWide(v);
                else if (k == "fileName") info.fileName = Utf8ToWide(v);
                else if (k == "mode") mode = (std::stoi(v) != 0) ? DownloadMode::Chunk : DownloadMode::Normal;
                else if (k == "safeMode") safeMode = (std::stoi(v) != 0);
                else if (k == "supportsRanges") info.supportsRanges = (std::stoi(v) != 0);
                else if (k == "canRangeResume") resume.canRangeResume = (std::stoi(v) != 0);
                else if (k == "stagingPath") resume.stagingPath = Utf8ToWide(v);
                else if (k == "totalBytes") { info.contentLength = std::stoull(v); resume.totalBytes = info.contentLength; }
                else if (k == "downloadedBytes") resume.downloadedBytes = std::stoull(v);
                else if (k == "numChunks") resume.numChunks = std::clamp(std::stoi(v), 1, kMaxChunks);
                else if (k.rfind("chunk", 0) == 0 && k.size() == 6) {
                    int idx = k[5] - '0';
                    if (idx >= 0 && idx < kMaxChunks) {
                        std::stringstream ss(v);
                        std::string a, b, c;
                        if (std::getline(ss, a, ',') && std::getline(ss, b, ',') && std::getline(ss, c)) {
                            resume.chunks[idx].start = std::stoull(a);
                            resume.chunks[idx].end = std::stoull(b);
                            resume.chunks[idx].received = std::stoull(c);
                        }
                    }
                }
            } catch (...) {}
        }
        mfs.close();

        bool partExists = !resume.stagingPath.empty() &&
                          (GetFileAttributesW(resume.stagingPath.c_str()) != INVALID_FILE_ATTRIBUTES);
        if (partExists && resume.canRangeResume && resume.downloadedBytes > 0 && !info.finalUrl.empty()) {
            info.valid = true;
            state_.urlText = url.empty() ? info.finalUrl : url;
            state_.linkInfo = info;
            state_.mode = mode;
            state_.safeMode = safeMode;
            resumeInfo_ = resume;
            state_.progress.totalBytes = resume.totalBytes;
            state_.progress.downloadedBytes = resume.downloadedBytes;
            state_.progress.activeChunks = resume.numChunks;
            for (int i = 0; i < resume.numChunks; ++i) {
                uint64_t len = (resume.chunks[i].end >= resume.chunks[i].start)
                    ? (resume.chunks[i].end - resume.chunks[i].start + 1) : 0;
                state_.progress.chunkProgress[i] = (len > 0)
                    ? std::min(1.0f, static_cast<float>(resume.chunks[i].received) / static_cast<float>(len))
                    : 0.0f;
            }
            state_.stage = AppStage::Paused;
            if (resume.totalBytes > 0) {
                state_.visualProgress = std::clamp(static_cast<float>(resume.downloadedBytes) / static_cast<float>(resume.totalBytes), 0.0f, 1.0f);
                state_.waveOpacity = 0.55f;
            }
            return;
        }
        if (!resume.stagingPath.empty()) SecurityScanner::DeleteStagedFile(resume.stagingPath);
        ClearResumeMeta();
        if (!url.empty()) savedUrl = url;
    }
    if (!savedUrl.empty()) state_.urlText = savedUrl;
}

LRESULT CALLBACK DropWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    DropWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<DropWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<DropWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->HandleMessage(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT DropWindow::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            renderer_.Render(state_);
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (!mouseTracking_) {
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
                TrackMouseEvent(&tme);
                mouseTracking_ = true;
            }
            float dipX = PxToDip(GET_X_LPARAM(lp));
            float dipY = PxToDip(GET_Y_LPARAM(lp));
            HitTarget next = renderer_.HitTest(dipX, dipY, state_);
            if (next != state_.hovered) {
                state_.hovered = next;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            mouseTracking_ = false;
            if (state_.hovered != HitTarget::None) {
                state_.hovered = HitTarget::None;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                if (state_.hovered == HitTarget::UrlInput || state_.hovered == HitTarget::SubQueryInput) {
                    SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                } else if (IsClickableTarget(state_.hovered)) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                } else {
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                }
                return TRUE;
            }
            break;

        case WM_LBUTTONDOWN: {
            SetFocus(hwnd_);
            float dipX = PxToDip(GET_X_LPARAM(lp));
            float dipY = PxToDip(GET_Y_LPARAM(lp));
            HitTarget t = renderer_.HitTest(dipX, dipY, state_);
            HandleHitClick(t, dipX, dipY);
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            float dipX = PxToDip(GET_X_LPARAM(lp));
            float dipY = PxToDip(GET_Y_LPARAM(lp));
            HitTarget t = renderer_.HitTest(dipX, dipY, state_);
            if (t == HitTarget::UrlInput && !state_.urlText.empty()) {
                state_.inputFocused = true;
                state_.urlAllSelected = true;
                RequestRedraw();
            } else if (t == HitTarget::SubQueryInput && !state_.subQueryText.empty()) {
                state_.subQueryFocused = true;
                state_.subQueryAllSelected = true;
                RequestRedraw();
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            float dipX = PxToDip(GET_X_LPARAM(lp));
            float dipY = PxToDip(GET_Y_LPARAM(lp));
            HitTarget t = renderer_.HitTest(dipX, dipY, state_);
            if (t == HitTarget::UrlInput || (state_.appMode == AppMode::Download && t == HitTarget::DragArea &&
                (state_.stage == AppStage::Idle || state_.stage == AppStage::Ready || state_.stage == AppStage::Error))) {
                PasteFromClipboard(true);
            } else if (t == HitTarget::SubQueryInput) {
                PasteFromClipboard(false);
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd_, &pt);
            HandleMouseWheel(GET_WHEEL_DELTA_WPARAM(wp), PxToDip(pt.x), PxToDip(pt.y));
            return 0;
        }

        case WM_KEYDOWN:
            if (HandleKeyDown(wp)) return 0;
            break;

        case WM_CHAR:
            HandleCharInput(static_cast<wchar_t>(wp));
            return 0;

        case WM_SIZE: {
            UINT w = LOWORD(lp);
            UINT h = HIWORD(lp);
            if (w > 0 && h > 0) renderer_.Resize(w, h, dpi_);
            UpdateAnimationTimer();
            UpdateVlcPollTimer();
            if (wp == SIZE_MINIMIZED && state_.stage != AppStage::Downloading) {
                SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
            }
            return 0;
        }

        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE && !NeedsAnimation()) {
                SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
            }
            return 0;

        case WM_DPICHANGED: {
            dpi_ = static_cast<float>(HIWORD(wp));
            auto* suggested = reinterpret_cast<RECT*>(lp);
            int w = DipToPx(static_cast<float>(kDownloadWidthDip));
            int h = DipToPx(static_cast<float>(kDownloadHeightDip));
            SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            renderer_.Resize(static_cast<UINT>(rc.right - rc.left), static_cast<UINT>(rc.bottom - rc.top), dpi_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_SETTINGCHANGE:
            UpdateThemePalette();
            ApplyWindowCornerAndTheme();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_DROPFILES: {
            HDROP hDrop = reinterpret_cast<HDROP>(wp);
            wchar_t path[MAX_PATH]{};
            if (DragQueryFileW(hDrop, 0, path, MAX_PATH)) {
                std::wstring dropped(path);
                DisarmForceKeep();
                state_.settingsOverlayOpen = false;
                state_.zipOverlayOpen = false;
                state_.appMode = AppMode::Subtitles;
                RefreshVlcEnvironmentStatusAsync();
                if (IsSubtitleFileExtension(dropped)) {
                    if (subEngine_.LoadFromFile(dropped)) {
                        state_.onlineSubs.clear();
                        state_.subScrollOffset = 0;
                        state_.subHasLoaded = true;
                        state_.subHasBangla = subEngine_.HasBangla();
                        state_.subCueCount = subEngine_.CueCount();
                        state_.subTranslatedCount = subEngine_.TranslatedCount();
                        state_.subLoadedLabel = std::filesystem::path(dropped).filename().wstring();
                        state_.subStatusText = L"Loaded local subtitle";
                        if (state_.subTargetBangla && !state_.subHasBangla) TriggerBanglaTranslation(true);
                        else ApplyActiveSubtitleToVlc();
                        RequestRedraw();
                    }
                } else {
                    AttachVideoSource(dropped, false, true);
                }
            }
            DragFinish(hDrop);
            return 0;
        }

        case WM_TIMER:
            if (wp == kAnimTimerId) {
                StepAnimation();
                return 0;
            }
            if (wp == kVlcPollTimerId) {
                RefreshVlcEnvironmentStatusAsync();
                return 0;
            }
            if (wp == kForceKeepTimerId) {
                if (forceKeepGuard_.SyncExpiry(GetTickCount64()) || state_.forceKeepArmed) {
                    DisarmForceKeep();
                    RequestRedraw();
                }
                return 0;
            }
            break;

        case WM_DROP_LINK_CHECKED: {
            LinkInfo info{};
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                info = pendingLinkInfo_;
            }
            if (!info.valid) {
                state_.stage = AppStage::Error;
                state_.errorMessage = info.errorMessage.empty() ? L"Link invalid or unreachable" : info.errorMessage;
                RequestRedraw();
                return 0;
            }
            state_.linkInfo = info;
            state_.stage = AppStage::Ready;
            state_.mode = (info.supportsRanges && (info.contentLength == 0 || info.contentLength >= 512 * 1024))
                ? DownloadMode::Chunk : DownloadMode::Normal;
            if (autoStartAfterCheck_) {
                autoStartAfterCheck_ = false;
                StartDownloadNow(nullptr);
            } else {
                RequestRedraw();
            }
            return 0;
        }

        case WM_DROP_PROGRESS_UPDATE: {
            ProgressSnapshot snap{};
            DownloadResumeInfo rInfo{};
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                snap = pendingProgress_;
                rInfo = pendingResumeSnapshot_;
            }
            if (state_.stage == AppStage::Downloading) {
                state_.progress = snap;
                resumeInfo_ = rInfo;
                if (rInfo.canRangeResume && rInfo.downloadedBytes >= lastCheckpointBytes_ + kCheckpointIntervalBytes) {
                    lastCheckpointBytes_ = rInfo.downloadedBytes;
                    SaveResumeMeta(rInfo);
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        case WM_DROP_DOWNLOAD_DONE: {
            DownloadStatus status{};
            DownloadResumeInfo rInfo{};
            std::wstring err;
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                status = pendingDlStatus_;
                rInfo = pendingResumeSnapshot_;
                err = pendingError_;
            }
            if (status == DownloadStatus::Paused) {
                resumeInfo_ = rInfo;
                SaveResumeMeta(rInfo);
                state_.stage = AppStage::Paused;
                RequestRedraw();
            } else if (status == DownloadStatus::Completed) {
                StartScanAsync(rInfo.stagingPath);
            } else if (status == DownloadStatus::Cancelled) {
                ResetToIdle(false);
            } else {
                ClearResumeMeta();
                state_.stage = AppStage::Error;
                state_.errorMessage = err.empty() ? L"Download interrupted" : err;
                RequestRedraw();
            }
            return 0;
        }

        case WM_DROP_SCAN_DONE: {
            ScanOutcome outcome{};
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                outcome = pendingScan_;
            }
            DisarmForceKeep();
            state_.scanOutcome = outcome;
            state_.stage = outcome.clean ? AppStage::Clean : AppStage::Threat;
            RequestRedraw();
            return 0;
        }

        case WM_DROP_ZIP_INSPECTED: {
            std::vector<ZipEntryInfo> entries;
            std::wstring err;
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                entries = std::move(pendingZipEntries_);
                err = pendingZipErr_;
            }
            state_.zipLoading = false;
            state_.zipEntries = std::move(entries);
            state_.zipScrollOffset = 0;
            state_.zipStatusText = !err.empty()
                ? err
                : (state_.zipEntries.empty() ? L"No files found in ZIP" : (std::to_wstring(state_.zipEntries.size()) + L" files in ZIP"));
            RequestRedraw();
            return 0;
        }

        case WM_DROP_ZIP_EXTRACT_DONE: {
            std::wstring err, outPath;
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                err = pendingZipErr_;
                outPath = pendingZipExtractPath_;
            }
            state_.zipStatusText = (err.empty() && !outPath.empty())
                ? (L"Saved: " + std::filesystem::path(outPath).filename().wstring())
                : (err.empty() ? L"Extraction failed" : err);
            RequestRedraw();
            return 0;
        }

        case WM_DROP_ONLINE_SUBS_READY: {
            std::wstring status;
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                state_.onlineSubs = std::move(pendingOnlineSubs_);
                status = pendingSubStatus_;
            }
            state_.subSearching = false;
            state_.subScrollOffset = 0;
            state_.subStatusText = status;
            RequestRedraw();
            return 0;
        }

        case WM_DROP_SUB_DOWNLOAD_DONE: {
            bool ok = false;
            std::wstring name;
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                ok = pendingApplyReadyOk_;
                name = pendingSubStatus_;
            }
            if (!ok) {
                state_.subStatusText = name.empty() ? L"Download failed" : name;
                RequestRedraw();
                return 0;
            }
            state_.onlineSubs.clear();
            state_.subScrollOffset = 0;
            state_.subHasLoaded = true;
            state_.subHasBangla = subEngine_.HasBangla();
            state_.subCueCount = subEngine_.CueCount();
            state_.subTranslatedCount = subEngine_.TranslatedCount();
            state_.subLoadedLabel = name;

            if (state_.subTargetBangla && !state_.subHasBangla) {
                TriggerBanglaTranslation(true);
            } else {
                ApplyActiveSubtitleToVlc();
            }
            RequestRedraw();
            return 0;
        }

        case WM_DROP_SUB_BATCH_READY: {
            bool doneOk = false;
            std::wstring status;
            size_t translated = 0;
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                doneOk = pendingSubOk_;
                status = pendingSubStatus_;
                translated = pendingSubTranslatedCount_;
            }
            state_.subHasBangla = subEngine_.HasBangla();
            state_.subTranslatedCount = doneOk ? subEngine_.TranslatedCount() : translated;
            state_.subStatusText = status;
            if (doneOk) {
                state_.subTranslating = false;
                if (pendingApplyAfterTranslate_) {
                    pendingApplyAfterTranslate_ = false;
                    ApplyActiveSubtitleToVlc();
                }
            }
            RequestRedraw();
            return 0;
        }

        case WM_DROP_VLC_STATUS_READY: {
            bool installed = false, syncCfg = false;
            VlcStatus vs{};
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                installed = pendingVlcInstalled_;
                syncCfg = pendingVlcSyncCfg_;
                vs = pendingVlcStatus_;
            }
            bool changed = (state_.vlcInstalled != installed) ||
                           (state_.liveVlcSyncConfigured != syncCfg) ||
                           (state_.vlcLiveConnected != vs.reachable) ||
                           (state_.vlcNowPlayingTitle != vs.currentTitle);
            state_.vlcInstalled = installed;
            state_.liveVlcSyncConfigured = syncCfg;
            state_.vlcLiveConnected = vs.reachable;
            state_.vlcNowPlayingTitle = vs.currentTitle;
            if (state_.subQueryText.empty() && !vs.currentTitle.empty()) {
                state_.subQueryText = SubtitleEngine::CleanTitleForQuery(std::filesystem::path(vs.currentTitle).stem().wstring());
                changed = true;
            }
            if (changed) RequestRedraw();
            return 0;
        }

        case WM_DROP_VLC_APPLY_DONE: {
            bool connected = false;
            std::wstring statusMsg;
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                connected = pendingVlcApplyConnected_;
                statusMsg = pendingVlcApplyStatus_;
            }
            if (connected) state_.vlcLiveConnected = true;
            state_.subStatusText = statusMsg;
            RequestRedraw();
            return 0;
        }

        case WM_DESTROY:
            closing_.store(true);
            SaveSettings();
            if (animTimerActive_) { KillTimer(hwnd_, kAnimTimerId); animTimerActive_ = false; }
            if (vlcPollTimerActive_) { KillTimer(hwnd_, kVlcPollTimerId); vlcPollTimerActive_ = false; }
            KillTimer(hwnd_, kForceKeepTimerId);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace drop
