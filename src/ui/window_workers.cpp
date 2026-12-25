#include "ui/window.hpp"
#include "core/utf.hpp"
#include "security/scanner.hpp"
#include "ui/window_helpers.hpp"

#include <commdlg.h>
#include <filesystem>

namespace drop {

void DropWindow::RefreshVlcEnvironmentStatusAsync() {
    if (closing_.load()) return;
    if (vlcPollBusy_.exchange(true)) return;
    if (vlcPollThread_.joinable()) vlcPollThread_.join();
    vlcPollThread_ = std::thread([this]() {
        bool installed = VlcLauncher::IsVlcInstalled();
        bool syncCfg = VlcLauncher::IsLiveSyncConfigured();
        VlcStatus vs = installed ? VlcLauncher::QueryLiveStatus() : VlcStatus{};
        {
            std::lock_guard<std::mutex> lock(pendingMutex_);
            pendingVlcInstalled_ = installed;
            pendingVlcSyncCfg_ = syncCfg;
            pendingVlcStatus_ = vs;
        }
        vlcPollBusy_.store(false);
        if (!closing_.load() && hwnd_) PostMessageW(hwnd_, WM_DROP_VLC_STATUS_READY, 0, 0);
    });
}

void DropWindow::TriggerLinkCheck(bool autoStartDownloadAfter) {
    if (state_.urlText.empty()) return;
    DisarmForceKeep();
    autoStartAfterCheck_ = autoStartDownloadAfter;
    state_.stage = AppStage::Checking;
    state_.errorMessage.clear();
    state_.urlAllSelected = false;
    SaveSettings();
    RequestRedraw();

    downloader_.CheckLinkAsync(state_.urlText, [this](const LinkInfo& info) {
        {
            std::lock_guard<std::mutex> lock(pendingMutex_);
            pendingLinkInfo_ = info;
        }
        if (!closing_.load() && hwnd_) PostMessageW(hwnd_, WM_DROP_LINK_CHECKED, 0, 0);
    });
}

void DropWindow::StartDownloadNow(const DownloadResumeInfo* resumeFrom) {
    if (!state_.linkInfo.valid) {
        TriggerLinkCheck(true);
        return;
    }
    DisarmForceKeep();
    if (!resumeFrom) {
        ClearResumeMeta();
        resumeInfo_ = DownloadResumeInfo{};
        state_.progress = ProgressSnapshot{};
        state_.visualProgress = 0.0f;
        lastCheckpointBytes_ = 0;
    } else {
        lastCheckpointBytes_ = resumeFrom->downloadedBytes;
    }
    state_.stage = AppStage::Downloading;
    state_.inputFocused = false;
    state_.urlAllSelected = false;
    SaveSettings();
    RequestRedraw();

    downloader_.StartDownloadAsync(
        state_.linkInfo,
        state_.mode,
        [this](const ProgressSnapshot& snap, const DownloadResumeInfo& rInfo) {
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                pendingProgress_ = snap;
                pendingResumeSnapshot_ = rInfo;
            }
            if (!closing_.load() && hwnd_) PostMessageW(hwnd_, WM_DROP_PROGRESS_UPDATE, 0, 0);
        },
        [this](DownloadStatus status, const DownloadResumeInfo& rInfo, const std::wstring& err) {
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                pendingDlStatus_ = status;
                pendingResumeSnapshot_ = rInfo;
                pendingError_ = err;
            }
            if (!closing_.load() && hwnd_) PostMessageW(hwnd_, WM_DROP_DOWNLOAD_DONE, 0, 0);
        },
        resumeFrom
    );
}

void DropWindow::PauseDownloadNow() {
    if (state_.stage == AppStage::Downloading) downloader_.Pause();
}

void DropWindow::ResumeDownloadNow() {
    if (state_.stage == AppStage::Paused) StartDownloadNow(&resumeInfo_);
}

void DropWindow::StartScanAsync(const std::wstring& stagingPath) {
    if (scanThread_.joinable()) scanThread_.join();
    DisarmForceKeep();
    ClearResumeMeta();

    const std::wstring destDir = downloadDir_;
    const std::wstring folderLabel = state_.downloadFolderName.empty() ? L"Downloads" : state_.downloadFolderName;

    if (!state_.safeMode) {
        std::wstring finalPath;
        if (SecurityScanner::MoveToFolder(stagingPath, destDir, state_.linkInfo.fileName, finalPath)) {
            state_.scanOutcome = ScanOutcome{};
            state_.scanOutcome.clean = true;
            state_.scanOutcome.skipped = true;
            state_.scanOutcome.stagingPath = stagingPath;
            state_.scanOutcome.finalPath = finalPath;
            state_.scanOutcome.reason = L"Saved directly to " + folderLabel + L" (scan off)";
            state_.stage = AppStage::Clean;
        } else {
            SecurityScanner::DeleteStagedFile(stagingPath);
            state_.errorMessage = L"Could not move file to destination folder";
            state_.stage = AppStage::Error;
        }
        RequestRedraw();
        return;
    }

    state_.stage = AppStage::Scanning;
    RequestRedraw();

    std::wstring targetName = state_.linkInfo.fileName;
    scanThread_ = std::thread([this, stagingPath, targetName, destDir, folderLabel]() {
        ScanOutcome outcome = SecurityScanner::ScanStagedFile(stagingPath, targetName);
        if (outcome.clean) {
            std::wstring finalPath;
            if (SecurityScanner::MoveToFolder(stagingPath, destDir, targetName, finalPath)) {
                outcome.finalPath = finalPath;
            } else {
                outcome.clean = false;
                outcome.reason = L"Clean file, but failed to move to " + folderLabel;
            }
        }
        {
            std::lock_guard<std::mutex> lock(pendingMutex_);
            pendingScan_ = outcome;
        }
        if (!closing_.load() && hwnd_) PostMessageW(hwnd_, WM_DROP_SCAN_DONE, 0, 0);
    });
}

void DropWindow::ResetToIdle(bool clearSavedUrl) {
    DisarmForceKeep();
    downloader_.Cancel();
    if (!resumeInfo_.stagingPath.empty()) SecurityScanner::DeleteStagedFile(resumeInfo_.stagingPath);
    ClearResumeMeta();
    resumeInfo_ = DownloadResumeInfo{};
    state_.stage = AppStage::Idle;
    if (clearSavedUrl) {
        state_.urlText.clear();
        SaveSettings();
    }
    state_.linkInfo = LinkInfo{};
    state_.progress = ProgressSnapshot{};
    state_.scanOutcome = ScanOutcome{};
    state_.errorMessage.clear();
    state_.urlAllSelected = false;
    state_.visualProgress = 0.0f;
    RequestRedraw();
}

void DropWindow::ChooseVideoFileDialog() {
    wchar_t fileBuf[MAX_PATH]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"Video Files\0*.mp4;*.mkv;*.webm;*.avi;*.mov;*.m4v;*.ts\0All Files\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        AttachVideoSource(fileBuf, false, true);
    }
}

void DropWindow::BrowseLocalSubtitleDialog() {
    wchar_t fileBuf[MAX_PATH]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"Subtitles\0*.srt;*.vtt;*.ass;*.ssa\0All Files\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        if (subEngine_.LoadFromFile(fileBuf)) {
            state_.onlineSubs.clear();
            state_.subScrollOffset = 0;
            state_.subHasLoaded = true;
            state_.subHasBangla = subEngine_.HasBangla();
            state_.subCueCount = subEngine_.CueCount();
            state_.subTranslatedCount = subEngine_.TranslatedCount();
            state_.subLoadedLabel = std::filesystem::path(fileBuf).filename().wstring();
            state_.subStatusText = L"Loaded local subtitle";
            if (state_.subTargetBangla && !state_.subHasBangla) {
                TriggerBanglaTranslation(true);
            } else {
                ApplyActiveSubtitleToVlc();
            }
            RequestRedraw();
        }
    }
}

void DropWindow::AttachVideoSource(const std::wstring& source, bool isUrl, bool autoSearchSubs, const std::wstring& displayTitle) {
    if (source.empty()) return;
    attachedVideoSource_ = source;
    attachedVideoIsUrl_ = isUrl;
    state_.hasAttachedVideo = true;
    std::wstring label = !displayTitle.empty()
        ? displayTitle
        : (isUrl ? source : std::filesystem::path(source).filename().wstring());
    state_.attachedVideoLabel = label;

    std::wstring stem = std::filesystem::path(label).stem().wstring();
    std::wstring cleanQ = SubtitleEngine::CleanTitleForQuery(stem);
    if (!cleanQ.empty()) state_.subQueryText = cleanQ;

    if (!isUrl && subEngine_.TryAutoLoadAdjacent(source)) {
        state_.onlineSubs.clear();
        state_.subScrollOffset = 0;
        state_.subHasLoaded = true;
        state_.subHasBangla = subEngine_.HasBangla();
        state_.subCueCount = subEngine_.CueCount();
        state_.subTranslatedCount = subEngine_.TranslatedCount();
        state_.subLoadedLabel = std::filesystem::path(subEngine_.ActiveFilePath()).filename().wstring();
        activeExportedSubPath_ = subEngine_.ActiveFilePath();
        state_.subStatusText = L"Local subtitle loaded";
    }
    if (autoSearchSubs && !state_.subQueryText.empty()) {
        TriggerSubtitleSearch();
    } else {
        RequestRedraw();
    }
}

void DropWindow::TriggerSubtitleSearch() {
    if (state_.subQueryText.empty() || state_.subSearching) return;
    state_.subSearching = true;
    state_.onlineSubs.clear();
    state_.subScrollOffset = 0;
    state_.subStatusText = L"Searching subtitles...";
    RequestRedraw();

    subEngine_.SearchOnlineAsync(state_.subQueryText, [this](const std::vector<OnlineSubResult>& res, const std::wstring& err) {
        {
            std::lock_guard<std::mutex> lock(pendingMutex_);
            pendingOnlineSubs_ = res;
            pendingSubStatus_ = res.empty()
                ? (err.empty() ? L"No subtitles found" : err)
                : (L"Found " + std::to_wstring(res.size()) + L" matching .srt files");
        }
        if (!closing_.load() && hwnd_) PostMessageW(hwnd_, WM_DROP_ONLINE_SUBS_READY, 0, 0);
    });
}

void DropWindow::ApplyOnlineSubtitleRow(size_t index) {
    if (index >= state_.onlineSubs.size()) return;
    if (subDlThread_.joinable()) subDlThread_.join();
    const OnlineSubResult chosen = state_.onlineSubs[index];
    std::wstring hint = attachedVideoSource_.empty() ? chosen.title : attachedVideoSource_;
    state_.subStatusText = L"Downloading .srt...";
    RequestRedraw();

    subDlThread_ = std::thread([this, chosen, hint]() {
        bool ok = subEngine_.DownloadAndLoadOnlineSub(chosen.downloadUrl, hint);
        {
            std::lock_guard<std::mutex> lock(pendingMutex_);
            pendingApplyReadyOk_ = ok;
            pendingSubStatus_ = ok ? chosen.title : L"Failed to download .srt";
        }
        if (!closing_.load() && hwnd_) PostMessageW(hwnd_, WM_DROP_SUB_DOWNLOAD_DONE, 0, 0);
    });
}

void DropWindow::TriggerBanglaTranslation(bool applyAfterFinish) {
    if (!subEngine_.HasCues()) return;
    pendingApplyAfterTranslate_ = applyAfterFinish;
    state_.subTranslating = true;
    state_.subStatusText = L"Translating to বাংলা...";
    RequestRedraw();

    std::wstring srcId = attachedVideoSource_.empty() ? subEngine_.ActiveFilePath() : attachedVideoSource_;
    subEngine_.TranslateToBanglaAsync(
        state_.playerSettings,
        srcId,
        false,
        [this](size_t translated, size_t, bool finished, const std::wstring& statusText) {
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                pendingSubOk_ = finished;
                pendingSubStatus_ = statusText;
                pendingSubTranslatedCount_ = translated;
            }
            if (!closing_.load() && hwnd_) PostMessageW(hwnd_, WM_DROP_SUB_BATCH_READY, 0, 0);
        }
    );
}

std::wstring DropWindow::BuildExportSubtitlePath(bool bangla) const {
    std::wstring suffix = bangla ? L".bn.srt" : L".en.srt";
    if (!attachedVideoSource_.empty() && !attachedVideoIsUrl_) {
        std::filesystem::path vp(attachedVideoSource_);
        return (vp.parent_path() / (vp.stem().wstring() + suffix)).wstring();
    }
    std::wstring baseName = state_.subQueryText.empty() ? L"drop_subtitle" : Downloader::SanitizeFileName(state_.subQueryText);
    return (std::filesystem::path(downloadDir_) / (baseName + suffix)).wstring();
}

void DropWindow::SaveSubtitleFileToDisk() {
    if (!subEngine_.HasCues()) {
        state_.subStatusText = L"Load a subtitle first";
        RequestRedraw();
        return;
    }
    bool useBn = state_.subTargetBangla && subEngine_.HasBangla();
    std::wstring outPath = BuildExportSubtitlePath(useBn);
    if (subEngine_.ExportSrt(outPath, useBn)) {
        activeExportedSubPath_ = outPath;
        state_.subStatusText = L"Saved: " + std::filesystem::path(outPath).filename().wstring();
    } else {
        state_.subStatusText = L"Failed saving .srt file";
    }
    RequestRedraw();
}

void DropWindow::ApplyActiveSubtitleToVlc() {
    state_.vlcInstalled = VlcLauncher::IsVlcInstalled();
    if (!state_.vlcInstalled) {
        state_.subStatusText = L"VLC Media Player is not installed";
        RequestRedraw();
        return;
    }
    if (!subEngine_.HasCues()) {
        state_.subStatusText = L"No subtitle loaded";
        RequestRedraw();
        return;
    }

    bool useBn = state_.subTargetBangla && subEngine_.HasBangla();
    std::wstring srtPath = BuildExportSubtitlePath(useBn);
    if (!subEngine_.ExportSrt(srtPath, useBn)) {
        srtPath = (std::filesystem::path(Downloader::GetAppDataDirectory()) / L"subs" / (useBn ? L"drop_live.bn.srt" : L"drop_live.en.srt")).wstring();
        subEngine_.ExportSrt(srtPath, useBn);
    }
    activeExportedSubPath_ = srtPath;

    if (vlcApplyThread_.joinable()) vlcApplyThread_.join();
    bool hasVideo = state_.hasAttachedVideo;
    std::wstring videoSrc = attachedVideoSource_;
    state_.subStatusText = L"Applying subtitle to VLC...";
    RequestRedraw();

    vlcApplyThread_ = std::thread([this, srtPath, useBn, hasVideo, videoSrc]() {
        bool liveOk = VlcLauncher::ApplySubtitleLive(srtPath);
        bool launchOk = false;
        if (!liveOk && hasVideo) {
            launchOk = VlcLauncher::LaunchVideo(videoSrc, srtPath);
        }
        std::wstring msg;
        if (liveOk) {
            msg = useBn ? L"Applied বাংলা subtitle to live VLC!" : L"Applied English subtitle to live VLC!";
        } else if (hasVideo) {
            msg = launchOk ? L"Launched VLC with subtitle" : L"Could not launch VLC";
        } else {
            msg = L"Saved .srt — Enable Live Sync or Choose Video";
        }
        {
            std::lock_guard<std::mutex> lock(pendingMutex_);
            pendingVlcApplyConnected_ = liveOk;
            pendingVlcApplyStatus_ = msg;
        }
        if (!closing_.load() && hwnd_) PostMessageW(hwnd_, WM_DROP_VLC_APPLY_DONE, 0, 0);
    });
}

void DropWindow::PlayAttachedInVlc() {
    state_.vlcInstalled = VlcLauncher::IsVlcInstalled();
    if (!state_.vlcInstalled) {
        state_.subStatusText = L"VLC Media Player is not installed";
        RequestRedraw();
        return;
    }
    std::wstring subToUse;
    if (subEngine_.HasCues()) {
        bool useBn = state_.subTargetBangla && subEngine_.HasBangla();
        subToUse = BuildExportSubtitlePath(useBn);
        if (!subEngine_.ExportSrt(subToUse, useBn)) {
            subToUse = (std::filesystem::path(Downloader::GetAppDataDirectory()) / L"subs" / L"drop_live.srt").wstring();
            subEngine_.ExportSrt(subToUse, useBn);
        }
        activeExportedSubPath_ = subToUse;
    }

    if (state_.hasAttachedVideo) {
        if (VlcLauncher::LaunchVideo(attachedVideoSource_, subToUse)) {
            state_.subStatusText = subToUse.empty() ? L"Opened in VLC" : L"Opened in VLC with subtitle";
        } else {
            state_.subStatusText = L"Failed to start VLC";
        }
        RequestRedraw();
    } else if (!subToUse.empty()) {
        ApplyActiveSubtitleToVlc();
    } else {
        state_.subStatusText = L"Choose a video or apply a subtitle first";
        RequestRedraw();
    }
}

void DropWindow::OpenZipInspector(const std::wstring& url, uint64_t knownSize) {
    state_.zipOverlayOpen = true;
    state_.zipLoading = true;
    state_.zipEntries.clear();
    state_.zipScrollOffset = 0;
    state_.zipStatusText = L"Reading remote ZIP index...";
    RequestRedraw();

    zipInspector_.InspectAsync(url, knownSize, [this](const std::vector<ZipEntryInfo>& entries, const std::wstring& err) {
        {
            std::lock_guard<std::mutex> lock(pendingMutex_);
            pendingZipEntries_ = entries;
            pendingZipErr_ = err;
        }
        if (!closing_.load() && hwnd_) PostMessageW(hwnd_, WM_DROP_ZIP_INSPECTED, 0, 0);
    });
}

} // namespace drop
