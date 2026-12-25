#include "ui/window.hpp"
#include "security/scanner.hpp"
#include "ui/window_helpers.hpp"

#include <algorithm>
#include <filesystem>

namespace drop {

void DropWindow::DisarmForceKeep() {
    if (hwnd_) KillTimer(hwnd_, kForceKeepTimerId);
    forceKeepGuard_.Reset();
    state_.forceKeepArmed = false;
}

void DropWindow::PasteFromClipboard(bool autoCheck) {
    std::wstring clip = ReadClipboardString(hwnd_);
    if (clip.empty()) return;

    if (state_.appMode == AppMode::Subtitles) {
        state_.subQueryText = clip;
        state_.subQueryFocused = true;
        state_.subQueryAllSelected = false;
        if (autoCheck) TriggerSubtitleSearch();
        else RequestRedraw();
        return;
    }

    if (state_.stage == AppStage::Downloading || state_.stage == AppStage::Paused ||
        state_.stage == AppStage::Scanning || state_.stage == AppStage::Clean ||
        state_.stage == AppStage::Threat) {
        ResetToIdle(false);
    }

    state_.urlText = clip;
    state_.inputFocused = true;
    state_.urlAllSelected = false;
    SaveSettings();
    if (autoCheck && LooksLikeUrl(clip)) {
        TriggerLinkCheck(false);
    } else {
        RequestRedraw();
    }
}

void DropWindow::ChooseDownloadFolder() {
    std::wstring picked = SecurityScanner::PickFolderDialog(hwnd_, downloadDir_);
    if (!picked.empty()) {
        downloadDir_ = picked;
        UpdateFolderDisplayName();
        SaveSettings();
        RequestRedraw();
    }
}

void DropWindow::HandleHitClick(HitTarget target, float, float) {
    switch (target) {
        case HitTarget::DragArea:
            state_.inputFocused = false;
            state_.subQueryFocused = false;
            state_.urlAllSelected = false;
            state_.subQueryAllSelected = false;
            RequestRedraw();
            ReleaseCapture();
            SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            return;

        case HitTarget::CloseBtn:
            DestroyWindow(hwnd_);
            return;

        case HitTarget::MinimizeBtn:
            ShowWindow(hwnd_, SW_MINIMIZE);
            return;

        case HitTarget::SettingsBtn:
            DisarmForceKeep();
            state_.settingsOverlayOpen = !state_.settingsOverlayOpen;
            if (state_.settingsOverlayOpen) {
                state_.zipOverlayOpen = false;
                RefreshVlcEnvironmentStatusAsync();
            }
            RequestRedraw();
            return;

        case HitTarget::ModeDownloadTab:
            DisarmForceKeep();
            state_.settingsOverlayOpen = false;
            state_.zipOverlayOpen = false;
            state_.appMode = AppMode::Download;
            state_.subQueryFocused = false;
            RequestRedraw();
            return;

        case HitTarget::ModeSubtitlesTab:
            DisarmForceKeep();
            state_.settingsOverlayOpen = false;
            state_.zipOverlayOpen = false;
            state_.appMode = AppMode::Subtitles;
            state_.inputFocused = false;
            RefreshVlcEnvironmentStatusAsync();
            RequestRedraw();
            return;

        // Downloader controls
        case HitTarget::UrlInput:
            state_.inputFocused = true;
            state_.subQueryFocused = false;
            state_.urlAllSelected = false;
            RequestRedraw();
            return;

        case HitTarget::ClearUrlBtn:
            ResetToIdle(true);
            state_.inputFocused = true;
            RequestRedraw();
            return;

        case HitTarget::PasteBtn:
            PasteFromClipboard(true);
            return;

        case HitTarget::ModeChunkBtn:
            state_.mode = DownloadMode::Chunk;
            RequestRedraw();
            return;

        case HitTarget::ModeNormalBtn:
            state_.mode = DownloadMode::Normal;
            RequestRedraw();
            return;

        case HitTarget::SafeToggleBtn:
            state_.safeMode = !state_.safeMode;
            SaveSettings();
            RequestRedraw();
            return;

        case HitTarget::FolderBtn:
            ChooseDownloadFolder();
            return;

        case HitTarget::DlCancelBtn:
            ResetToIdle(false);
            return;

        case HitTarget::DlPauseBtn:
            if (state_.stage == AppStage::Downloading) PauseDownloadNow();
            else if (state_.stage == AppStage::Paused) ResumeDownloadNow();
            return;

        case HitTarget::PrimaryActionBtn:
            if (state_.stage == AppStage::Checking) {
                downloader_.Cancel();
                ResetToIdle(false);
            } else if (state_.stage == AppStage::Ready) {
                StartDownloadNow(nullptr);
            } else if (state_.stage == AppStage::Clean) {
                if (state_.linkInfo.isVideo && !state_.scanOutcome.keptAtUserRisk &&
                    !state_.scanOutcome.finalPath.empty()) {
                    state_.appMode = AppMode::Subtitles;
                    AttachVideoSource(state_.scanOutcome.finalPath, false, false);
                    PlayAttachedInVlc();
                } else if (!state_.scanOutcome.finalPath.empty()) {
                    SecurityScanner::RevealInExplorer(state_.scanOutcome.finalPath);
                }
            } else if (state_.stage == AppStage::Threat) {
                DisarmForceKeep();
                if (!state_.scanOutcome.stagingPath.empty()) {
                    SecurityScanner::DeleteStagedFile(state_.scanOutcome.stagingPath);
                }
                ResetToIdle(false);
            } else {
                TriggerLinkCheck(true);
            }
            return;

        case HitTarget::SecondaryActionBtn:
            if (state_.stage == AppStage::Ready && state_.linkInfo.isVideo) {
                std::wstring streamUrl = state_.linkInfo.finalUrl.empty() ? state_.urlText : state_.linkInfo.finalUrl;
                state_.appMode = AppMode::Subtitles;
                AttachVideoSource(streamUrl, true, true, state_.linkInfo.fileName);
                VlcLauncher::LaunchVideo(streamUrl, activeExportedSubPath_);
                RequestRedraw();
            } else if (state_.stage == AppStage::Ready && state_.linkInfo.isZip) {
                std::wstring url = state_.linkInfo.finalUrl.empty() ? state_.urlText : state_.linkInfo.finalUrl;
                OpenZipInspector(url, state_.linkInfo.contentLength);
            } else if (state_.stage == AppStage::Clean) {
                ResetToIdle(true);
            } else if (state_.stage == AppStage::Threat) {
                // Double confirmation: first click arms inline, second click pops explicit consent dialog.
                const ForceKeepStep step = forceKeepGuard_.OnClick(GetTickCount64());
                if (step == ForceKeepStep::Armed) {
                    state_.forceKeepArmed = true;
                    if (hwnd_) SetTimer(hwnd_, kForceKeepTimerId, static_cast<UINT>(kForceKeepArmTimeoutMs), nullptr);
                    RequestRedraw();
                    return;
                }

                DisarmForceKeep();
                RequestRedraw();
                const std::wstring consentMsg = BuildForceKeepConsentMessage(state_.scanOutcome.reason);
                const int answer = MessageBoxW(
                    hwnd_,
                    consentMsg.c_str(),
                    L"Drop — Confirm Override",
                    MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2
                );
                if (answer != IDYES) {
                    RequestRedraw();
                    return;
                }

                std::wstring finalPath;
                if (!state_.scanOutcome.stagingPath.empty() &&
                    SecurityScanner::MoveToFolder(state_.scanOutcome.stagingPath, downloadDir_, state_.linkInfo.fileName, finalPath)) {
                    state_.scanOutcome.clean = false;
                    state_.scanOutcome.keptAtUserRisk = true;
                    state_.scanOutcome.finalPath = finalPath;
                    state_.scanOutcome.reason = L"Kept manually — unverified (at your own risk)";
                    state_.stage = AppStage::Clean;
                } else {
                    state_.stage = AppStage::Error;
                    state_.errorMessage = L"Could not move staged file";
                }
                RequestRedraw();
            }
            return;

        // Subtitle Finder controls
        case HitTarget::SubQueryInput:
            state_.subQueryFocused = true;
            state_.inputFocused = false;
            state_.subQueryAllSelected = false;
            RequestRedraw();
            return;

        case HitTarget::SubClearBtn:
            state_.subQueryText.clear();
            state_.subQueryAllSelected = false;
            state_.onlineSubs.clear();
            state_.subScrollOffset = 0;
            state_.subQueryFocused = true;
            RequestRedraw();
            return;

        case HitTarget::SubSearchBtn:
            TriggerSubtitleSearch();
            return;

        case HitTarget::SubLangBanglaBtn:
        case HitTarget::SubLangEngBtn: {
            bool wantBn = (target == HitTarget::SubLangBanglaBtn);
            if (state_.subTargetBangla != wantBn) {
                state_.subTargetBangla = wantBn;
                SaveSettings();
                if (wantBn && subEngine_.HasCues() && !subEngine_.HasBangla() && !state_.subTranslating) {
                    TriggerBanglaTranslation(true);
                } else if (subEngine_.HasCues()) {
                    ApplyActiveSubtitleToVlc();
                } else {
                    RequestRedraw();
                }
            }
            return;
        }

        case HitTarget::SubBrowseSrtBtn:
            BrowseLocalSubtitleDialog();
            return;

        case HitTarget::SubChooseVideoBtn:
            ChooseVideoFileDialog();
            return;

        case HitTarget::SubSaveBtn:
            SaveSubtitleFileToDisk();
            return;

        case HitTarget::SubPlayVlcBtn:
            PlayAttachedInVlc();
            return;

        case HitTarget::SubApplyRow0:
        case HitTarget::SubApplyRow1:
        case HitTarget::SubApplyRow2: {
            int row = static_cast<int>(target) - static_cast<int>(HitTarget::SubApplyRow0);
            ApplyOnlineSubtitleRow(static_cast<size_t>(state_.subScrollOffset + row));
            return;
        }

        // ZIP overlay
        case HitTarget::ZipCloseBtn:
            state_.zipOverlayOpen = false;
            RequestRedraw();
            return;

        case HitTarget::ZipActionItem0:
        case HitTarget::ZipActionItem1:
        case HitTarget::ZipActionItem2:
        case HitTarget::ZipActionItem3:
        case HitTarget::ZipActionItem4: {
            int row = static_cast<int>(target) - static_cast<int>(HitTarget::ZipActionItem0);
            size_t idx = static_cast<size_t>(state_.zipScrollOffset + row);
            if (idx < state_.zipEntries.size()) {
                const auto& entry = state_.zipEntries[idx];
                std::wstring srcUrl = state_.linkInfo.finalUrl.empty() ? state_.urlText : state_.linkInfo.finalUrl;
                if (entry.method == 0 && entry.isVideo) {
                    std::wstring proxyUrl = zipInspector_.StartLocalStreamProxy(srcUrl, entry);
                    if (!proxyUrl.empty()) {
                        state_.zipOverlayOpen = false;
                        state_.appMode = AppMode::Subtitles;
                        std::wstring vName = std::filesystem::path(entry.name).filename().wstring();
                        AttachVideoSource(proxyUrl, true, true, vName);
                        VlcLauncher::LaunchVideo(proxyUrl, activeExportedSubPath_);
                        RequestRedraw();
                    }
                } else if (entry.method == 0) {
                    state_.zipStatusText = L"Extracting " + std::filesystem::path(entry.name).filename().wstring() + L"...";
                    RequestRedraw();
                    zipInspector_.ExtractEntryAsync(srcUrl, entry, downloadDir_,
                        [this](bool ok, const std::wstring& savedPath, const std::wstring& err) {
                            {
                                std::lock_guard<std::mutex> lock(pendingMutex_);
                                pendingZipExtractPath_ = ok ? savedPath : L"";
                                pendingZipErr_ = ok ? L"" : err;
                            }
                            if (!closing_.load() && hwnd_) PostMessageW(hwnd_, WM_DROP_ZIP_EXTRACT_DONE, 0, 0);
                        });
                }
            }
            return;
        }

        // Settings overlay
        case HitTarget::SetCloseBtn:
            state_.settingsOverlayOpen = false;
            RequestRedraw();
            return;

        case HitTarget::SetLiveSyncBtn: {
            bool wantSync = !state_.liveVlcSyncConfigured;
            if (VlcLauncher::SetLiveSyncConfigured(wantSync)) {
                state_.liveVlcSyncConfigured = wantSync;
                RefreshVlcEnvironmentStatusAsync();
            }
            RequestRedraw();
            return;
        }

        case HitTarget::SetForceThemeBtn:
            state_.themeOverride = (state_.themeOverride + 1) % 3;
            UpdateThemePalette();
            ApplyWindowCornerAndTheme();
            SaveSettings();
            RequestRedraw();
            return;

        case HitTarget::SetFolderBtn:
            ChooseDownloadFolder();
            return;

        case HitTarget::SetDefaultLangBtn:
            state_.subTargetBangla = !state_.subTargetBangla;
            SaveSettings();
            RequestRedraw();
            return;

        default:
            return;
    }
}

void DropWindow::HandleMouseWheel(int delta, float, float) {
    int step = (delta > 0) ? -1 : 1;
    if (state_.zipOverlayOpen && state_.zipEntries.size() > static_cast<size_t>(kZipVisibleRows)) {
        int maxOff = static_cast<int>(state_.zipEntries.size()) - kZipVisibleRows;
        int next = std::clamp(state_.zipScrollOffset + step, 0, maxOff);
        if (next != state_.zipScrollOffset) {
            state_.zipScrollOffset = next;
            RequestRedraw();
        }
    } else if (!state_.settingsOverlayOpen && !state_.zipOverlayOpen &&
               state_.appMode == AppMode::Subtitles && state_.onlineSubs.size() > static_cast<size_t>(kSubVisibleRows)) {
        int maxOff = static_cast<int>(state_.onlineSubs.size()) - kSubVisibleRows;
        int next = std::clamp(state_.subScrollOffset + step, 0, maxOff);
        if (next != state_.subScrollOffset) {
            state_.subScrollOffset = next;
            RequestRedraw();
        }
    }
}

void DropWindow::HandleCharInput(wchar_t ch) {
    if (ch < 32 || ch == 127) return;
    if (state_.appMode == AppMode::Download && state_.inputFocused && state_.stage != AppStage::Checking) {
        if (state_.urlAllSelected) {
            state_.urlText.clear();
            state_.urlAllSelected = false;
        }
        state_.urlText.push_back(ch);
        if (state_.stage == AppStage::Ready || state_.stage == AppStage::Error) {
            state_.stage = AppStage::Idle;
            state_.errorMessage.clear();
        }
        RequestRedraw();
    } else if (state_.appMode == AppMode::Subtitles && state_.subQueryFocused) {
        if (state_.subQueryAllSelected) {
            state_.subQueryText.clear();
            state_.subQueryAllSelected = false;
        }
        state_.subQueryText.push_back(ch);
        RequestRedraw();
    }
}

bool DropWindow::HandleKeyDown(WPARAM vk) {
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;

    if (vk == VK_ESCAPE) {
        if (state_.forceKeepArmed) {
            DisarmForceKeep();
            RequestRedraw();
            return true;
        }
        if (state_.settingsOverlayOpen) {
            state_.settingsOverlayOpen = false;
            RequestRedraw();
            return true;
        }
        if (state_.zipOverlayOpen) {
            state_.zipOverlayOpen = false;
            RequestRedraw();
            return true;
        }
        if (state_.urlAllSelected || state_.subQueryAllSelected) {
            state_.urlAllSelected = false;
            state_.subQueryAllSelected = false;
            RequestRedraw();
            return true;
        }
        return false;
    }

    if (ctrl && (vk == 'A' || vk == 'a')) {
        if (state_.appMode == AppMode::Download && !state_.urlText.empty()) {
            state_.inputFocused = true;
            state_.urlAllSelected = true;
            RequestRedraw();
            return true;
        }
        if (state_.appMode == AppMode::Subtitles && !state_.subQueryText.empty()) {
            state_.subQueryFocused = true;
            state_.subQueryAllSelected = true;
            RequestRedraw();
            return true;
        }
        return false;
    }

    if (ctrl && (vk == 'V' || vk == 'v')) {
        PasteFromClipboard(state_.appMode == AppMode::Download);
        return true;
    }

    if (ctrl && (vk == 'C' || vk == 'c')) {
        if (state_.appMode == AppMode::Download && !state_.urlText.empty()) {
            WriteClipboardString(hwnd_, state_.urlText);
            return true;
        }
        if (state_.appMode == AppMode::Subtitles && !state_.subQueryText.empty()) {
            WriteClipboardString(hwnd_, state_.subQueryText);
            return true;
        }
        return false;
    }

    if (vk == VK_BACK) {
        if (state_.appMode == AppMode::Download && state_.inputFocused && state_.stage != AppStage::Checking) {
            if (state_.urlAllSelected) {
                state_.urlText.clear();
                state_.urlAllSelected = false;
            } else if (!state_.urlText.empty()) {
                state_.urlText.pop_back();
            }
            if (state_.stage == AppStage::Ready || state_.stage == AppStage::Error) {
                state_.stage = AppStage::Idle;
                state_.errorMessage.clear();
            }
            RequestRedraw();
            return true;
        }
        if (state_.appMode == AppMode::Subtitles && state_.subQueryFocused) {
            if (state_.subQueryAllSelected) {
                state_.subQueryText.clear();
                state_.subQueryAllSelected = false;
            } else if (!state_.subQueryText.empty()) {
                state_.subQueryText.pop_back();
            }
            RequestRedraw();
            return true;
        }
        return false;
    }

    if (vk == VK_RETURN) {
        if (state_.appMode == AppMode::Download) {
            if (state_.stage == AppStage::Ready) StartDownloadNow(nullptr);
            else if (state_.stage == AppStage::Idle || state_.stage == AppStage::Error) TriggerLinkCheck(true);
            return true;
        }
        if (state_.appMode == AppMode::Subtitles) {
            TriggerSubtitleSearch();
            return true;
        }
    }
    return false;
}

} // namespace drop
