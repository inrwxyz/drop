#include "ui/renderer.hpp"
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace drop {

void Renderer::DrawDownloaderBody(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const RenderState& state) {
    const float W = viewW_;
    const float pad = 20.0f;

    if (state.stage == AppStage::Idle || state.stage == AppStage::Checking ||
        state.stage == AppStage::Ready || state.stage == AppStage::Error) {
        brush->SetColor(ToD2D(palette_.inputBg));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.urlInput, 11.0f, 11.0f), brush);

        if (state.inputFocused) {
            brush->SetColor(ToD2D(palette_.inputFocusBorder));
            rt->DrawRoundedRectangle(D2D1::RoundedRect(layout_.urlInput, 11.0f, 11.0f), brush, 1.2f);
        }

        float textRightLimit = state.urlText.empty() ? (layout_.pasteBtn.left - 8.0f) : (layout_.clearUrlBtn.left - 6.0f);
        D2D1_RECT_F textRect = D2D1::RectF(layout_.urlInput.left + 14.0f, layout_.urlInput.top,
                                           std::max(layout_.urlInput.left + 40.0f, textRightLimit), layout_.urlInput.bottom);

        if (state.urlText.empty()) {
            brush->SetColor(ToD2D(palette_.textMuted));
            const wchar_t* ph = L"Paste URL, or drop a video / .zip / .srt anywhere...";
            rt->DrawTextW(ph, static_cast<UINT32>(wcslen(ph)), fontBody_.Get(), textRect, brush);
        } else {
            std::wstring display = state.urlText;
            if (display.size() > 46) display = L"..." + display.substr(display.size() - 43);

            if (state.urlAllSelected) {
                Microsoft::WRL::ComPtr<IDWriteTextLayout> tl;
                float maxW = std::max(1.0f, textRect.right - textRect.left);
                float maxH = std::max(1.0f, textRect.bottom - textRect.top);
                if (SUCCEEDED(dwrite_->CreateTextLayout(display.c_str(), static_cast<UINT32>(display.size()),
                                                        fontBody_.Get(), maxW, maxH, &tl))) {
                    DWRITE_TEXT_METRICS metrics{};
                    if (SUCCEEDED(tl->GetMetrics(&metrics))) {
                        float selW = std::min(maxW, metrics.widthIncludingTrailingWhitespace + 6.0f);
                        float midY = (textRect.top + textRect.bottom) * 0.5f;
                        brush->SetColor(ToD2D(palette_.textPrimary, 0.18f));
                        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(textRect.left - 2.0f, midY - 11.0f, textRect.left + selW, midY + 11.0f), 4.0f, 4.0f), brush);
                    }
                }
            }

            brush->SetColor(ToD2D(palette_.textPrimary));
            rt->DrawTextW(display.c_str(), static_cast<UINT32>(display.size()), fontBody_.Get(), textRect, brush);

            if (state.inputFocused && state.stage != AppStage::Checking && !state.urlAllSelected) {
                Microsoft::WRL::ComPtr<IDWriteTextLayout> tl;
                float maxW = std::max(1.0f, textRect.right - textRect.left);
                float maxH = std::max(1.0f, textRect.bottom - textRect.top);
                if (SUCCEEDED(dwrite_->CreateTextLayout(display.c_str(), static_cast<UINT32>(display.size()),
                                                        fontBody_.Get(), maxW, maxH, &tl))) {
                    DWRITE_TEXT_METRICS metrics{};
                    if (SUCCEEDED(tl->GetMetrics(&metrics))) {
                        float caretX = std::min(textRect.right - 2.0f, textRect.left + metrics.widthIncludingTrailingWhitespace + 1.5f);
                        float midY = (textRect.top + textRect.bottom) * 0.5f;
                        rt->DrawLine(D2D1::Point2F(caretX, midY - 8.5f), D2D1::Point2F(caretX, midY + 8.5f), brush, 1.3f);
                    }
                }
            }

            if (state.hovered == HitTarget::ClearUrlBtn) {
                brush->SetColor(ToD2D(palette_.surfaceHover));
                rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.clearUrlBtn, 6.0f, 6.0f), brush);
            }
            brush->SetColor(ToD2D(palette_.textSecondary));
            float clx = (layout_.clearUrlBtn.left + layout_.clearUrlBtn.right) * 0.5f;
            float cly = (layout_.clearUrlBtn.top + layout_.clearUrlBtn.bottom) * 0.5f;
            rt->DrawLine(D2D1::Point2F(clx - 3.5f, cly - 3.5f), D2D1::Point2F(clx + 3.5f, cly + 3.5f), brush, 1.3f);
            rt->DrawLine(D2D1::Point2F(clx + 3.5f, cly - 3.5f), D2D1::Point2F(clx - 3.5f, cly + 3.5f), brush, 1.3f);
        }

        brush->SetColor(ToD2D(state.hovered == HitTarget::PasteBtn ? palette_.surfaceHover : palette_.surface));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.pasteBtn, 7.0f, 7.0f), brush);
        brush->SetColor(ToD2D(palette_.textPrimary));
        rt->DrawTextW(L"Paste", 5, fontSmall_.Get(), layout_.pasteBtn, brush);

        D2D1_RECT_F metaRect = D2D1::RectF(pad + 2.0f, 120.0f, W - pad, 178.0f);
        if (state.stage == AppStage::Checking) {
            D2D1_RECT_F track = D2D1::RectF(pad, 136.0f, W - pad, 140.0f);
            brush->SetColor(ToD2D(palette_.chunkTrack));
            rt->FillRoundedRectangle(D2D1::RoundedRect(track, 2.0f, 2.0f), brush);

            float span = (W - 2 * pad);
            float barW = span * 0.34f;
            float xStart = pad + (state.shimmerPhase * (span + barW)) - barW;
            D2D1_RECT_F glow = D2D1::RectF(std::max(pad, xStart), 136.0f, std::min(W - pad, xStart + barW), 140.0f);
            if (glow.right > glow.left) {
                brush->SetColor(ToD2D(palette_.textPrimary, 0.7f));
                rt->FillRoundedRectangle(D2D1::RoundedRect(glow, 2.0f, 2.0f), brush);
            }
            brush->SetColor(ToD2D(palette_.textSecondary));
            D2D1_RECT_F sub = D2D1::RectF(pad + 2.0f, 148.0f, W - pad, 172.0f);
            const wchar_t* msg = L"Validating link, size, parallel ranges & media type...";
            rt->DrawTextW(msg, static_cast<UINT32>(wcslen(msg)), fontStatus_.Get(), sub, brush);
        } else if (state.stage == AppStage::Ready) {
            brush->SetColor(ToD2D(palette_.textPrimary));
            D2D1_RECT_F nameRect = D2D1::RectF(pad + 2.0f, 120.0f, W - pad, 144.0f);
            rt->DrawTextW(state.linkInfo.fileName.c_str(), static_cast<UINT32>(state.linkInfo.fileName.size()),
                           fontBodyBold_.Get(), nameRect, brush);

            std::wstring sub = (state.linkInfo.contentLength > 0 ? FormatBytes(state.linkInfo.contentLength) : L"Unknown size");
            if (state.linkInfo.isVideo) sub += L"  ·  Streamable directly in VLC";
            else if (state.linkInfo.isZip) sub += L"  ·  ZIP Archive (Stream video via Range Proxy)";
            else if (state.linkInfo.supportsRanges && state.linkInfo.contentLength >= 512 * 1024) sub += L"  ·  8-Chunk parallel ready";
            else sub += L"  ·  Normal stream";

            brush->SetColor(ToD2D(palette_.textSecondary));
            D2D1_RECT_F subRect = D2D1::RectF(pad + 2.0f, 144.0f, W - pad, 168.0f);
            rt->DrawTextW(sub.c_str(), static_cast<UINT32>(sub.size()), fontStatus_.Get(), subRect, brush);
        } else if (state.stage == AppStage::Error) {
            brush->SetColor(ToD2D(palette_.accentThreat));
            rt->DrawTextW(state.errorMessage.c_str(), static_cast<UINT32>(state.errorMessage.size()),
                           fontStatus_.Get(), metaRect, brush);
        } else {
            brush->SetColor(ToD2D(palette_.textMuted));
            const wchar_t* hint = L"Ctrl+A selects URL · Right-click pastes · Drop video/.zip to open in VLC + find বাংলা subs";
            rt->DrawTextW(hint, static_cast<UINT32>(wcslen(hint)), fontStatus_.Get(), metaRect, brush);
        }
    }
    else if (state.stage == AppStage::Downloading || state.stage == AppStage::Paused) {
        brush->SetColor(ToD2D(palette_.textPrimary));
        D2D1_RECT_F nameRect = D2D1::RectF(pad, 68.0f, W - pad - 96.0f, 94.0f);
        rt->DrawTextW(state.linkInfo.fileName.c_str(), static_cast<UINT32>(state.linkInfo.fileName.size()),
                       fontBodyBold_.Get(), nameRect, brush);

        std::wstring pctStr = L"...";
        if (state.progress.totalBytes > 0) {
            int pct = static_cast<int>(std::round(std::clamp(state.visualProgress, 0.0f, 1.0f) * 100.0f));
            pctStr = std::to_wstring(pct) + L"%";
        }
        D2D1_RECT_F pctRect = D2D1::RectF(W - pad - 96.0f, 64.0f, W - pad, 98.0f);
        rt->DrawTextW(pctStr.c_str(), static_cast<UINT32>(pctStr.size()), fontMetric_.Get(), pctRect, brush);

        std::wstring leftMetric = (state.stage == AppStage::Paused) ? L"Paused" : FormatSpeed(state.progress.speedBytesPerSec);
        std::wstring stats = leftMetric + L"  ·  " + FormatBytes(state.progress.downloadedBytes);
        if (state.progress.totalBytes > 0) stats += L" / " + FormatBytes(state.progress.totalBytes);
        brush->SetColor(ToD2D(palette_.textSecondary));
        D2D1_RECT_F statRect = D2D1::RectF(pad, 98.0f, W - pad, 122.0f);
        rt->DrawTextW(stats.c_str(), static_cast<UINT32>(stats.size()), fontStatus_.Get(), statRect, brush);

        int bars = (state.mode == DownloadMode::Chunk) ? std::max(1, state.progress.activeChunks) : 1;
        float gap = (bars > 1) ? 5.0f : 0.0f;
        float totalW = W - 2.0f * pad;
        float barW = (totalW - gap * static_cast<float>(bars - 1)) / static_cast<float>(bars);
        float barY = 148.0f;
        float barH = 5.0f;

        for (int i = 0; i < bars; ++i) {
            float bx = pad + static_cast<float>(i) * (barW + gap);
            D2D1_RECT_F track = D2D1::RectF(bx, barY, bx + barW, barY + barH);
            brush->SetColor(ToD2D(palette_.chunkTrack));
            rt->FillRoundedRectangle(D2D1::RoundedRect(track, 2.5f, 2.5f), brush);

            float fillRatio = (bars == 1) ? state.visualProgress : state.progress.chunkProgress[i];
            fillRatio = std::clamp(fillRatio, 0.0f, 1.0f);
            if (fillRatio > 0.005f) {
                D2D1_RECT_F fill = D2D1::RectF(bx, barY, bx + barW * fillRatio, barY + barH);
                brush->SetColor(ToD2D(palette_.chunkFill, state.stage == AppStage::Paused ? 0.55f : 1.0f));
                rt->FillRoundedRectangle(D2D1::RoundedRect(fill, 2.5f, 2.5f), brush);
            }
        }
    }
    else if (state.stage == AppStage::Scanning) {
        float cx = pad + 30.0f;
        float cy = 124.0f;
        for (int r = 0; r < 3; ++r) {
            float p = std::fmod(state.scanPhase + r * 0.333f, 1.0f);
            float radius = 14.0f + p * 26.0f;
            brush->SetColor(ToD2D(palette_.textPrimary, (1.0f - p) * 0.45f));
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), brush, 1.3f);
        }
        DrawShieldIcon(rt, brush, cx, cy, 18.0f, ToD2D(palette_.textPrimary), false);

        brush->SetColor(ToD2D(palette_.textPrimary));
        D2D1_RECT_F titleRect = D2D1::RectF(pad + 76.0f, 102.0f, W - pad, 126.0f);
        const wchar_t* title = L"Checking file in Temp staging...";
        rt->DrawTextW(title, static_cast<UINT32>(wcslen(title)), fontBodyBold_.Get(), titleRect, brush);

        brush->SetColor(ToD2D(palette_.textSecondary));
        D2D1_RECT_F subRect = D2D1::RectF(pad + 76.0f, 126.0f, W - pad, 150.0f);
        const wchar_t* sub = L"Magic-byte verification + Windows Defender scan";
        rt->DrawTextW(sub, static_cast<UINT32>(wcslen(sub)), fontStatus_.Get(), subRect, brush);
    }
    else if (state.stage == AppStage::Clean) {
        float cx = pad + 24.0f;
        float cy = 120.0f;
        if (state.scanOutcome.keptAtUserRisk) {
            brush->SetColor(ToD2D(palette_.accentWarn, 0.18f));
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 22.0f, 22.0f), brush);
            DrawWarningIcon(rt, brush, cx, cy, 16.0f, ToD2D(palette_.accentWarn));
        } else {
            brush->SetColor(ToD2D(palette_.accentClean, 0.16f));
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 22.0f, 22.0f), brush);
            DrawCheckIcon(rt, brush, cx, cy, 16.0f, ToD2D(palette_.accentClean));
        }

        brush->SetColor(ToD2D(palette_.textPrimary));
        D2D1_RECT_F nameRect = D2D1::RectF(pad + 62.0f, 98.0f, W - pad, 122.0f);
        rt->DrawTextW(state.linkInfo.fileName.c_str(), static_cast<UINT32>(state.linkInfo.fileName.size()),
                       fontBodyBold_.Get(), nameRect, brush);

        brush->SetColor(ToD2D(state.scanOutcome.keptAtUserRisk ? palette_.accentWarn : palette_.textSecondary));
        D2D1_RECT_F subRect = D2D1::RectF(pad + 62.0f, 122.0f, W - pad, 146.0f);
        rt->DrawTextW(state.scanOutcome.reason.c_str(), static_cast<UINT32>(state.scanOutcome.reason.size()),
                       fontStatus_.Get(), subRect, brush);
    }
    else if (state.stage == AppStage::Threat) {
        float cx = pad + 24.0f;
        float cy = 120.0f;
        const auto& tone = state.forceKeepArmed ? palette_.accentWarn : palette_.accentThreat;
        brush->SetColor(ToD2D(tone, 0.18f));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 22.0f, 22.0f), brush);
        DrawWarningIcon(rt, brush, cx, cy, 16.0f, ToD2D(tone));

        brush->SetColor(ToD2D(palette_.textPrimary));
        D2D1_RECT_F titleRect = D2D1::RectF(pad + 62.0f, 94.0f, W - pad, 118.0f);
        const wchar_t* t = L"Flagged in Temp — held before moving";
        rt->DrawTextW(t, static_cast<UINT32>(wcslen(t)), fontBodyBold_.Get(), titleRect, brush);

        brush->SetColor(ToD2D(tone));
        D2D1_RECT_F subRect = D2D1::RectF(pad + 62.0f, 118.0f, W - pad, 146.0f);
        std::wstring msg = state.forceKeepArmed
            ? L"Click Confirm Keep only if you trust this file (sole risk)."
            : state.scanOutcome.reason;
        rt->DrawTextW(msg.c_str(), static_cast<UINT32>(msg.size()), fontStatus_.Get(), subRect, brush);
    }
}

void Renderer::DrawDownloaderFooter(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const RenderState& state) {
    const float pad = 20.0f;
    const float H = viewH_;
    const float footY1 = H - 54.0f;
    const float footY2 = H - 20.0f;

    if (state.stage == AppStage::Idle || state.stage == AppStage::Ready || state.stage == AppStage::Error) {
        D2D1_RECT_F segBg = D2D1::RectF(layout_.modeChunkBtn.left - 3.0f, footY1, layout_.modeNormalBtn.right + 3.0f, footY2);
        brush->SetColor(ToD2D(palette_.surface));
        rt->FillRoundedRectangle(D2D1::RoundedRect(segBg, 10.0f, 10.0f), brush);

        D2D1_RECT_F activePill = (state.mode == DownloadMode::Chunk) ? layout_.modeChunkBtn : layout_.modeNormalBtn;
        brush->SetColor(ToD2D(palette_.pillActiveBg));
        rt->FillRoundedRectangle(D2D1::RoundedRect(activePill, 7.5f, 7.5f), brush);

        brush->SetColor(ToD2D(state.mode == DownloadMode::Chunk ? palette_.pillActiveText : palette_.textSecondary));
        rt->DrawTextW(L"Chunk", 5, fontSmall_.Get(), layout_.modeChunkBtn, brush);

        brush->SetColor(ToD2D(state.mode == DownloadMode::Normal ? palette_.pillActiveText : palette_.textSecondary));
        rt->DrawTextW(L"Normal", 6, fontSmall_.Get(), layout_.modeNormalBtn, brush);

        brush->SetColor(ToD2D(state.safeMode ? palette_.surfaceHover : palette_.surface));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.safeToggleBtn, 10.0f, 10.0f), brush);
        DrawShieldIcon(rt, brush, layout_.safeToggleBtn.left + 14.0f, (footY1 + footY2) * 0.5f, 10.0f,
                       ToD2D(state.safeMode ? palette_.textPrimary : palette_.textMuted), state.safeMode);
        D2D1_RECT_F safeTxt = D2D1::RectF(layout_.safeToggleBtn.left + 21.0f, footY1, layout_.safeToggleBtn.right - 4.0f, footY2);
        brush->SetColor(ToD2D(state.safeMode ? palette_.textPrimary : palette_.textMuted));
        rt->DrawTextW(L"Safe", 4, fontSmall_.Get(), safeTxt, brush);

        brush->SetColor(ToD2D(state.hovered == HitTarget::FolderBtn ? palette_.surfaceHover : palette_.surface));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.folderBtn, 10.0f, 10.0f), brush);
        DrawFolderIcon(rt, brush, layout_.folderBtn.left + 14.0f, (footY1 + footY2) * 0.5f, 10.5f,
                       ToD2D(palette_.textSecondary));
        std::wstring folderLabel = state.downloadFolderName.empty() ? L"Downloads" : state.downloadFolderName;
        D2D1_RECT_F folderTxt = D2D1::RectF(layout_.folderBtn.left + 24.0f, footY1, layout_.folderBtn.right - 6.0f, footY2);
        brush->SetColor(ToD2D(palette_.textPrimary));
        rt->DrawTextW(folderLabel.c_str(), static_cast<UINT32>(folderLabel.size()), fontStatus_.Get(), folderTxt, brush);

        if (state.stage == AppStage::Ready && (state.linkInfo.isVideo || state.linkInfo.isZip)) {
            brush->SetColor(ToD2D(state.hovered == HitTarget::SecondaryActionBtn ? palette_.surfaceHover : palette_.surface));
            rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.secondaryBtn, 10.0f, 10.0f), brush);
            brush->SetColor(ToD2D(palette_.textPrimary));
            const wchar_t* secLbl = state.linkInfo.isVideo ? L"Stream in VLC" : L"Inspect ZIP";
            rt->DrawTextW(secLbl, static_cast<UINT32>(wcslen(secLbl)), fontSmall_.Get(), layout_.secondaryBtn, brush);
        }

        bool canDownload = !state.urlText.empty();
        brush->SetColor(ToD2D(palette_.primaryBtnBg, canDownload ? (state.hovered == HitTarget::PrimaryActionBtn ? 0.88f : 1.0f) : 0.30f));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.primaryBtn, 10.0f, 10.0f), brush);
        brush->SetColor(ToD2D(palette_.primaryBtnText, canDownload ? 1.0f : 0.7f));
        const wchar_t* dlLabel = (state.stage == AppStage::Ready) ? L"Download" : L"Check & Go";
        rt->DrawTextW(dlLabel, static_cast<UINT32>(wcslen(dlLabel)), fontSmall_.Get(), layout_.primaryBtn, brush);
    }
    else if (state.stage == AppStage::Checking) {
        D2D1_RECT_F infoRect = D2D1::RectF(pad, footY1, layout_.primaryBtn.left - 12.0f, footY2);
        brush->SetColor(ToD2D(palette_.textMuted));
        const wchar_t* tag = state.safeMode ? L"Temp staging · Auto scan on finish" : L"Direct download · Scan off";
        rt->DrawTextW(tag, static_cast<UINT32>(wcslen(tag)), fontStatus_.Get(), infoRect, brush);

        brush->SetColor(ToD2D(state.hovered == HitTarget::PrimaryActionBtn ? palette_.surfaceHover : palette_.surface));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.primaryBtn, 10.0f, 10.0f), brush);
        brush->SetColor(ToD2D(palette_.textPrimary));
        rt->DrawTextW(L"Cancel", 6, fontSmall_.Get(), layout_.primaryBtn, brush);
    }
    else if (state.stage == AppStage::Downloading || state.stage == AppStage::Paused) {
        D2D1_RECT_F infoRect = D2D1::RectF(pad, footY1, layout_.dlCancelBtn.left - 10.0f, footY2);
        brush->SetColor(ToD2D(palette_.textMuted));
        const wchar_t* tag = (state.stage == AppStage::Paused)
            ? (state.linkInfo.supportsRanges ? L"Paused · Ready to resume" : L"Paused · Restarts on resume")
            : (state.safeMode ? L"Temp staging · Auto scan" : L"Direct save · Scan off");
        rt->DrawTextW(tag, static_cast<UINT32>(wcslen(tag)), fontStatus_.Get(), infoRect, brush);

        brush->SetColor(ToD2D(state.hovered == HitTarget::DlCancelBtn ? palette_.surfaceHover : palette_.surface));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.dlCancelBtn, 10.0f, 10.0f), brush);
        brush->SetColor(ToD2D(palette_.textSecondary));
        rt->DrawTextW(L"Cancel", 6, fontSmall_.Get(), layout_.dlCancelBtn, brush);

        bool isPaused = (state.stage == AppStage::Paused);
        brush->SetColor(ToD2D(palette_.primaryBtnBg, state.hovered == HitTarget::DlPauseBtn ? 0.88f : 1.0f));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.dlPauseBtn, 10.0f, 10.0f), brush);
        brush->SetColor(ToD2D(palette_.primaryBtnText));
        const wchar_t* prLabel = isPaused ? L"Resume" : L"Pause";
        rt->DrawTextW(prLabel, static_cast<UINT32>(wcslen(prLabel)), fontSmall_.Get(), layout_.dlPauseBtn, brush);
    }
    else if (state.stage == AppStage::Clean) {
        brush->SetColor(ToD2D(state.hovered == HitTarget::SecondaryActionBtn ? palette_.surfaceHover : palette_.surface));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.secondaryBtn, 10.0f, 10.0f), brush);
        brush->SetColor(ToD2D(palette_.textPrimary));
        rt->DrawTextW(L"New Link", 8, fontSmall_.Get(), layout_.secondaryBtn, brush);

        brush->SetColor(ToD2D(palette_.primaryBtnBg, state.hovered == HitTarget::PrimaryActionBtn ? 0.88f : 1.0f));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.primaryBtn, 10.0f, 10.0f), brush);
        brush->SetColor(ToD2D(palette_.primaryBtnText));
        const wchar_t* openLbl = (state.linkInfo.isVideo && !state.scanOutcome.keptAtUserRisk)
            ? L"Play in VLC"
            : L"Open Folder";
        rt->DrawTextW(openLbl, static_cast<UINT32>(wcslen(openLbl)), fontSmall_.Get(), layout_.primaryBtn, brush);
    }
    else if (state.stage == AppStage::Threat) {
        if (state.forceKeepArmed) {
            brush->SetColor(ToD2D(palette_.accentWarn, state.hovered == HitTarget::SecondaryActionBtn ? 0.28f : 0.18f));
            rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.secondaryBtn, 10.0f, 10.0f), brush);
            brush->SetColor(ToD2D(palette_.accentWarn, 0.85f));
            rt->DrawRoundedRectangle(D2D1::RoundedRect(layout_.secondaryBtn, 10.0f, 10.0f), brush, 1.2f);
            brush->SetColor(ToD2D(palette_.accentWarn));
            rt->DrawTextW(L"Confirm Keep", 12, fontSmall_.Get(), layout_.secondaryBtn, brush);
        } else {
            brush->SetColor(ToD2D(state.hovered == HitTarget::SecondaryActionBtn ? palette_.surfaceHover : palette_.surface));
            rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.secondaryBtn, 10.0f, 10.0f), brush);
            brush->SetColor(ToD2D(palette_.textPrimary));
            rt->DrawTextW(L"Force Keep", 10, fontSmall_.Get(), layout_.secondaryBtn, brush);
        }

        brush->SetColor(ToD2D(palette_.accentThreat, state.hovered == HitTarget::PrimaryActionBtn ? 0.86f : 1.0f));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.primaryBtn, 10.0f, 10.0f), brush);
        brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        rt->DrawTextW(L"Delete & Clean", 14, fontSmall_.Get(), layout_.primaryBtn, brush);
    }
}

void Renderer::DrawSubtitleFinderView(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const RenderState& state) {
    const float W = viewW_;
    const float H = viewH_;
    const float pad = 18.0f;

    brush->SetColor(ToD2D(palette_.inputBg));
    rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.subQueryInput, 9.0f, 9.0f), brush);
    if (state.subQueryFocused) {
        brush->SetColor(ToD2D(palette_.inputFocusBorder));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(layout_.subQueryInput, 9.0f, 9.0f), brush, 1.2f);
    }

    float qRight = state.subQueryText.empty() ? (layout_.subQueryInput.right - 10.0f) : (layout_.subClearBtn.left - 4.0f);
    D2D1_RECT_F qRect = D2D1::RectF(layout_.subQueryInput.left + 12.0f, layout_.subQueryInput.top,
                                     std::max(layout_.subQueryInput.left + 32.0f, qRight), layout_.subQueryInput.bottom);

    if (state.subQueryText.empty()) {
        brush->SetColor(ToD2D(palette_.textMuted));
        const wchar_t* ph = L"Movie / series name, or drop video / .srt...";
        rt->DrawTextW(ph, static_cast<UINT32>(wcslen(ph)), fontBody_.Get(), qRect, brush);
    } else {
        std::wstring disp = state.subQueryText;
        if (disp.size() > 42) disp = L"..." + disp.substr(disp.size() - 39);
        if (state.subQueryAllSelected) {
            Microsoft::WRL::ComPtr<IDWriteTextLayout> tl;
            float maxW = std::max(1.0f, qRect.right - qRect.left);
            float maxH = std::max(1.0f, qRect.bottom - qRect.top);
            if (SUCCEEDED(dwrite_->CreateTextLayout(disp.c_str(), static_cast<UINT32>(disp.size()), fontBody_.Get(), maxW, maxH, &tl))) {
                DWRITE_TEXT_METRICS m{};
                if (SUCCEEDED(tl->GetMetrics(&m))) {
                    float midY = (qRect.top + qRect.bottom) * 0.5f;
                    brush->SetColor(ToD2D(palette_.textPrimary, 0.18f));
                    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(qRect.left - 2.0f, midY - 10.0f, qRect.left + std::min(maxW, m.widthIncludingTrailingWhitespace + 6.0f), midY + 10.0f), 4.0f, 4.0f), brush);
                }
            }
        }
        brush->SetColor(ToD2D(palette_.textPrimary));
        rt->DrawTextW(disp.c_str(), static_cast<UINT32>(disp.size()), fontBody_.Get(), qRect, brush);
        if (state.subQueryFocused && !state.subQueryAllSelected) {
            Microsoft::WRL::ComPtr<IDWriteTextLayout> tl;
            float maxW = std::max(1.0f, qRect.right - qRect.left);
            float maxH = std::max(1.0f, qRect.bottom - qRect.top);
            if (SUCCEEDED(dwrite_->CreateTextLayout(disp.c_str(), static_cast<UINT32>(disp.size()), fontBody_.Get(), maxW, maxH, &tl))) {
                DWRITE_TEXT_METRICS m{};
                if (SUCCEEDED(tl->GetMetrics(&m))) {
                    float cx = std::min(qRect.right - 2.0f, qRect.left + m.widthIncludingTrailingWhitespace + 1.5f);
                    float midY = (qRect.top + qRect.bottom) * 0.5f;
                    rt->DrawLine(D2D1::Point2F(cx, midY - 8.0f), D2D1::Point2F(cx, midY + 8.0f), brush, 1.3f);
                }
            }
        }
        if (state.hovered == HitTarget::SubClearBtn) {
            brush->SetColor(ToD2D(palette_.surfaceHover));
            rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.subClearBtn, 6.0f, 6.0f), brush);
        }
        brush->SetColor(ToD2D(palette_.textSecondary));
        float clx = (layout_.subClearBtn.left + layout_.subClearBtn.right) * 0.5f;
        float cly = (layout_.subClearBtn.top + layout_.subClearBtn.bottom) * 0.5f;
        rt->DrawLine(D2D1::Point2F(clx - 3.5f, cly - 3.5f), D2D1::Point2F(clx + 3.5f, cly + 3.5f), brush, 1.3f);
        rt->DrawLine(D2D1::Point2F(clx + 3.5f, cly - 3.5f), D2D1::Point2F(clx - 3.5f, cly + 3.5f), brush, 1.3f);
    }

    bool canSearch = !state.subQueryText.empty() && !state.subSearching;
    brush->SetColor(ToD2D(palette_.primaryBtnBg, canSearch ? (state.hovered == HitTarget::SubSearchBtn ? 0.88f : 1.0f) : 0.35f));
    rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.subSearchBtn, 8.5f, 8.5f), brush);
    brush->SetColor(ToD2D(palette_.primaryBtnText));
    const wchar_t* searchLbl = state.subSearching ? L"Searching" : L"Find Subs";
    rt->DrawTextW(searchLbl, static_cast<UINT32>(wcslen(searchLbl)), fontSmall_.Get(), layout_.subSearchBtn, brush);

    D2D1_RECT_F langBg = D2D1::RectF(pad, 92.0f, layout_.subLangEngBtn.right + 3.0f, 118.0f);
    brush->SetColor(ToD2D(palette_.surface));
    rt->FillRoundedRectangle(D2D1::RoundedRect(langBg, 7.5f, 7.5f), brush);

    D2D1_RECT_F actLang = state.subTargetBangla ? layout_.subLangBanglaBtn : layout_.subLangEngBtn;
    brush->SetColor(ToD2D(palette_.pillActiveBg));
    rt->FillRoundedRectangle(D2D1::RoundedRect(actLang, 5.5f, 5.5f), brush);

    brush->SetColor(ToD2D(state.subTargetBangla ? palette_.pillActiveText : palette_.textSecondary));
    rt->DrawTextW(L"বাংলা Auto", 10, fontSmall_.Get(), layout_.subLangBanglaBtn, brush);
    brush->SetColor(ToD2D(!state.subTargetBangla ? palette_.pillActiveText : palette_.textSecondary));
    rt->DrawTextW(L"English", 7, fontSmall_.Get(), layout_.subLangEngBtn, brush);

    brush->SetColor(ToD2D(state.hovered == HitTarget::SubBrowseSrtBtn ? palette_.surfaceHover : palette_.surface));
    rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.subBrowseSrtBtn, 7.5f, 7.5f), brush);
    brush->SetColor(ToD2D(palette_.textPrimary));
    rt->DrawTextW(L"+ .srt File", 11, fontSmall_.Get(), layout_.subBrowseSrtBtn, brush);

    std::wstring vlcBadge = !state.vlcInstalled
        ? L"VLC not found"
        : (state.vlcLiveConnected
            ? (state.vlcNowPlayingTitle.empty() ? L"VLC Connected" : (L"VLC: " + state.vlcNowPlayingTitle))
            : (state.liveVlcSyncConfigured ? L"VLC Sync Ready" : L"VLC Ready"));
    brush->SetColor(ToD2D(state.vlcLiveConnected ? palette_.accentClean : (!state.vlcInstalled ? palette_.accentThreat : palette_.textMuted)));
    rt->DrawTextW(vlcBadge.c_str(), static_cast<UINT32>(vlcBadge.size()), fontSmallRight_.Get(),
                  D2D1::RectF(layout_.subBrowseSrtBtn.right + 8.0f, 92.0f, W - pad, 118.0f), brush);

    D2D1_RECT_F boxR = D2D1::RectF(pad, 124.0f, W - pad, H - 54.0f);
    brush->SetColor(ToD2D(palette_.inputBg));
    rt->FillRoundedRectangle(D2D1::RoundedRect(boxR, 10.0f, 10.0f), brush);

    if (state.subSearching) {
        float barY = (boxR.top + boxR.bottom) * 0.5f - 10.0f;
        D2D1_RECT_F track = D2D1::RectF(pad + 30.0f, barY, W - pad - 30.0f, barY + 4.0f);
        brush->SetColor(ToD2D(palette_.chunkTrack));
        rt->FillRoundedRectangle(D2D1::RoundedRect(track, 2.0f, 2.0f), brush);
        float span = (track.right - track.left);
        float bw = span * 0.32f;
        float xs = track.left + state.shimmerPhase * (span + bw) - bw;
        D2D1_RECT_F glow = D2D1::RectF(std::max(track.left, xs), barY, std::min(track.right, xs + bw), barY + 4.0f);
        if (glow.right > glow.left) {
            brush->SetColor(ToD2D(palette_.textPrimary, 0.8f));
            rt->FillRoundedRectangle(D2D1::RoundedRect(glow, 2.0f, 2.0f), brush);
        }
        brush->SetColor(ToD2D(palette_.textSecondary));
        std::wstring sm = L"Searching subtitles for \"" + state.subQueryText + L"\"...";
        D2D1_RECT_F msgR = D2D1::RectF(pad + 14.0f, barY + 12.0f, W - pad - 14.0f, barY + 34.0f);
        fontStatus_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        rt->DrawTextW(sm.c_str(), static_cast<UINT32>(sm.size()), fontStatus_.Get(), msgR, brush);
        fontStatus_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    } else if (!state.onlineSubs.empty()) {
        for (int i = 0; i < kSubVisibleRows; ++i) {
            size_t idx = static_cast<size_t>(state.subScrollOffset + i);
            if (idx >= state.onlineSubs.size()) break;
            const auto& item = state.onlineSubs[idx];
            D2D1_RECT_F rr = D2D1::RectF(pad + 7.0f, 128.0f + i * 33.0f, W - pad - 7.0f, 128.0f + i * 33.0f + 29.0f);
            brush->SetColor(ToD2D(palette_.surface, 0.65f));
            rt->FillRoundedRectangle(D2D1::RoundedRect(rr, 6.5f, 6.5f), brush);

            D2D1_RECT_F titleR = D2D1::RectF(rr.left + 10.0f, rr.top, layout_.subApplyBtns[i].left - 44.0f, rr.bottom);
            brush->SetColor(ToD2D(palette_.textPrimary));
            rt->DrawTextW(item.title.c_str(), static_cast<UINT32>(item.title.size()), fontSmallLeft_.Get(), titleR, brush);

            std::wstring tag = L"[" + item.language + L"]";
            D2D1_RECT_F tagR = D2D1::RectF(layout_.subApplyBtns[i].left - 42.0f, rr.top, layout_.subApplyBtns[i].left - 6.0f, rr.bottom);
            brush->SetColor(ToD2D(palette_.textSecondary));
            rt->DrawTextW(tag.c_str(), static_cast<UINT32>(tag.size()), fontSmallRight_.Get(), tagR, brush);

            HitTarget ht = static_cast<HitTarget>(static_cast<int>(HitTarget::SubApplyRow0) + i);
            bool hov = (state.hovered == ht);
            brush->SetColor(ToD2D(hov ? palette_.primaryBtnBg : palette_.surfaceHover));
            rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.subApplyBtns[i], 5.5f, 5.5f), brush);
            brush->SetColor(ToD2D(hov ? palette_.primaryBtnText : palette_.textPrimary));
            const wchar_t* lbl = state.subTargetBangla ? L"বাংলা + Apply" : L"Apply VLC";
            rt->DrawTextW(lbl, static_cast<UINT32>(wcslen(lbl)), fontSmall_.Get(), layout_.subApplyBtns[i], brush);
        }
    } else {
        float midY = (boxR.top + boxR.bottom) * 0.5f;
        std::wstring heading = state.subHasLoaded
            ? (L"Loaded: " + state.subLoadedLabel + L" (" + std::to_wstring(state.subCueCount) + L" lines" +
               (state.subHasBangla ? L" · বাংলা ready)" : L")"))
            : (state.subStatusText.empty() ? L"No subtitles loaded yet" : state.subStatusText);
        std::wstring subHint = state.subTranslating
            ? (L"Translating to বাংলা: " + std::to_wstring(state.subTranslatedCount) + L" / " + std::to_wstring(state.subCueCount))
            : L"Search a movie name or drop any .mp4 / .mkv / .srt file here.";

        fontBodyBold_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fontStatus_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        brush->SetColor(ToD2D(palette_.textPrimary));
        rt->DrawTextW(heading.c_str(), static_cast<UINT32>(heading.size()), fontBodyBold_.Get(),
                      D2D1::RectF(pad + 14.0f, midY - 22.0f, W - pad - 14.0f, midY + 2.0f), brush);
        brush->SetColor(ToD2D(palette_.textSecondary));
        rt->DrawTextW(subHint.c_str(), static_cast<UINT32>(subHint.size()), fontStatus_.Get(),
                      D2D1::RectF(pad + 14.0f, midY + 2.0f, W - pad - 14.0f, midY + 24.0f), brush);
        fontBodyBold_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        fontStatus_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    const float footY1 = H - 46.0f;
    const float footY2 = H - 16.0f;
    std::wstring vidLbl = state.hasAttachedVideo
        ? state.attachedVideoLabel
        : (state.subHasLoaded ? (std::to_wstring(state.subCueCount) + L" lines ready") : L"No video selected");
    brush->SetColor(ToD2D(palette_.textSecondary));
    rt->DrawTextW(vidLbl.c_str(), static_cast<UINT32>(vidLbl.size()), fontStatus_.Get(),
                  D2D1::RectF(pad, footY1, layout_.subChooseVideoBtn.left - 8.0f, footY2), brush);

    brush->SetColor(ToD2D(state.hovered == HitTarget::SubChooseVideoBtn ? palette_.surfaceHover : palette_.surface));
    rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.subChooseVideoBtn, 8.0f, 8.0f), brush);
    brush->SetColor(ToD2D(palette_.textPrimary));
    rt->DrawTextW(L"+ Video", 7, fontSmall_.Get(), layout_.subChooseVideoBtn, brush);

    bool canSave = state.subHasLoaded;
    brush->SetColor(ToD2D(state.hovered == HitTarget::SubSaveBtn ? palette_.surfaceHover : palette_.surface, canSave ? 1.0f : 0.40f));
    rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.subSaveBtn, 8.0f, 8.0f), brush);
    brush->SetColor(ToD2D(palette_.textPrimary, canSave ? 1.0f : 0.5f));
    rt->DrawTextW(L"Save .srt", 9, fontSmall_.Get(), layout_.subSaveBtn, brush);

    bool canPlay = state.vlcInstalled && (state.hasAttachedVideo || state.subHasLoaded);
    brush->SetColor(ToD2D(palette_.primaryBtnBg, canPlay ? (state.hovered == HitTarget::SubPlayVlcBtn ? 0.88f : 1.0f) : 0.32f));
    rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.subPlayVlcBtn, 8.0f, 8.0f), brush);
    brush->SetColor(ToD2D(palette_.primaryBtnText, canPlay ? 1.0f : 0.65f));
    const wchar_t* playLbl = (!state.hasAttachedVideo && state.vlcLiveConnected && state.subHasLoaded) ? L"Apply VLC" : L"Play in VLC";
    rt->DrawTextW(playLbl, static_cast<UINT32>(wcslen(playLbl)), fontSmall_.Get(), layout_.subPlayVlcBtn, brush);
}

void Renderer::DrawZipOverlay(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const RenderState& state) {
    brush->SetColor(ToD2D(palette_.inputBg));
    rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.zipPanel, 11.0f, 11.0f), brush);

    brush->SetColor(ToD2D(palette_.textPrimary));
    D2D1_RECT_F headR = D2D1::RectF(layout_.zipPanel.left + 12.0f, layout_.zipPanel.top + 6.0f,
                                    layout_.zipCloseBtn.left - 8.0f, layout_.zipPanel.top + 34.0f);
    std::wstring title = state.zipStatusText.empty() ? L"Remote ZIP Inspector" : state.zipStatusText;
    rt->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()), fontBodyBold_.Get(), headR, brush);

    brush->SetColor(ToD2D(state.hovered == HitTarget::ZipCloseBtn ? palette_.surfaceHover : palette_.surface));
    rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.zipCloseBtn, 7.0f, 7.0f), brush);
    brush->SetColor(ToD2D(palette_.textPrimary));
    rt->DrawTextW(L"Close", 5, fontSmall_.Get(), layout_.zipCloseBtn, brush);

    float rowTop = layout_.zipPanel.top + 42.0f;
    for (int i = 0; i < kZipVisibleRows; ++i) {
        size_t idx = static_cast<size_t>(state.zipScrollOffset + i);
        if (idx >= state.zipEntries.size()) break;
        const auto& e = state.zipEntries[idx];
        D2D1_RECT_F rowR = D2D1::RectF(layout_.zipPanel.left + 10.0f, rowTop + i * 33.0f,
                                       layout_.zipPanel.right - 10.0f, rowTop + i * 33.0f + 28.0f);
        brush->SetColor(ToD2D(palette_.surface, 0.55f));
        rt->FillRoundedRectangle(D2D1::RoundedRect(rowR, 6.5f, 6.5f), brush);

        D2D1_RECT_F nameR = D2D1::RectF(rowR.left + 10.0f, rowR.top, layout_.zipActionBtns[i].left - 74.0f, rowR.bottom);
        brush->SetColor(ToD2D(palette_.textPrimary));
        rt->DrawTextW(e.name.c_str(), static_cast<UINT32>(e.name.size()), fontSmallLeft_.Get(), nameR, brush);

        std::wstring meta = FormatBytes(e.uncompressedSize);
        D2D1_RECT_F metaR = D2D1::RectF(layout_.zipActionBtns[i].left - 72.0f, rowR.top, layout_.zipActionBtns[i].left - 6.0f, rowR.bottom);
        brush->SetColor(ToD2D(palette_.textSecondary));
        rt->DrawTextW(meta.c_str(), static_cast<UINT32>(meta.size()), fontSmallRight_.Get(), metaR, brush);

        HitTarget ht = static_cast<HitTarget>(static_cast<int>(HitTarget::ZipActionItem0) + i);
        bool canStream = (e.method == 0 && e.isVideo);
        bool canExtract = (e.method == 0);
        if (canExtract) {
            brush->SetColor(ToD2D(canStream ? palette_.primaryBtnBg : (state.hovered == ht ? palette_.surfaceHover : palette_.surface)));
            rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.zipActionBtns[i], 5.5f, 5.5f), brush);
            brush->SetColor(ToD2D(canStream ? palette_.primaryBtnText : palette_.textPrimary));
            const wchar_t* act = canStream ? L"Stream VLC" : L"Extract";
            rt->DrawTextW(act, static_cast<UINT32>(wcslen(act)), fontSmall_.Get(), layout_.zipActionBtns[i], brush);
        }
    }
}

void Renderer::DrawSettingsOverlay(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const RenderState& state) {
    brush->SetColor(ToD2D(palette_.inputBg));
    rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.settingsPanel, 11.0f, 11.0f), brush);

    brush->SetColor(ToD2D(palette_.textPrimary));
    D2D1_RECT_F titleR = D2D1::RectF(layout_.settingsPanel.left + 14.0f, layout_.settingsPanel.top + 6.0f,
                                     layout_.setCloseBtn.left - 8.0f, layout_.settingsPanel.top + 34.0f);
    const wchar_t* title = L"Settings";
    rt->DrawTextW(title, static_cast<UINT32>(wcslen(title)), fontBodyBold_.Get(), titleR, brush);

    brush->SetColor(ToD2D(palette_.primaryBtnBg, state.hovered == HitTarget::SetCloseBtn ? 0.88f : 1.0f));
    rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.setCloseBtn, 7.0f, 7.0f), brush);
    brush->SetColor(ToD2D(palette_.primaryBtnText));
    rt->DrawTextW(L"Done", 4, fontSmall_.Get(), layout_.setCloseBtn, brush);

    float sL = layout_.settingsPanel.left + 14.0f;
    float sR = layout_.settingsPanel.right - 14.0f;

    auto drawRow = [&](const D2D1_RECT_F& btnR, HitTarget ht, const std::wstring& label, const std::wstring& val, bool highlight = false) {
        brush->SetColor(ToD2D(palette_.textSecondary));
        D2D1_RECT_F lblR = D2D1::RectF(sL, btnR.top, btnR.left - 10.0f, btnR.bottom);
        rt->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()), fontSmallLeft_.Get(), lblR, brush);

        brush->SetColor(ToD2D(highlight ? palette_.pillActiveBg : (state.hovered == ht ? palette_.surfaceHover : palette_.surface)));
        rt->FillRoundedRectangle(D2D1::RoundedRect(btnR, 7.0f, 7.0f), brush);
        brush->SetColor(ToD2D(highlight ? palette_.pillActiveText : palette_.textPrimary));
        rt->DrawTextW(val.c_str(), static_cast<UINT32>(val.size()), fontSmall_.Get(), btnR, brush);
    };

    std::wstring syncTxt   = state.liveVlcSyncConfigured ? L"Enabled (vlcrc)" : L"Enable Sync";
    std::wstring themeTxt  = (state.themeOverride == 1) ? L"Dark" : ((state.themeOverride == 2) ? L"Light" : L"System");
    std::wstring folderTxt = state.downloadFolderName.empty() ? L"Downloads" : state.downloadFolderName;
    std::wstring langTxt   = state.subTargetBangla ? L"বাংলা (Free Translate)" : L"English Only";

    drawRow(layout_.setLiveSyncBtn,    HitTarget::SetLiveSyncBtn,    L"Live VLC Subtitle Sync",  syncTxt, state.liveVlcSyncConfigured);
    drawRow(layout_.setForceThemeBtn,  HitTarget::SetForceThemeBtn,  L"Theme Appearance",        themeTxt);
    drawRow(layout_.setFolderBtn,      HitTarget::SetFolderBtn,      L"Download Folder",         folderTxt);
    drawRow(layout_.setDefaultLangBtn, HitTarget::SetDefaultLangBtn, L"Default Subtitle Output", langTxt);

    std::wstring vlcStatus = state.vlcInstalled
        ? L"VLC Media Player detected on this PC (Free offline .bn.srt ready)."
        : L"VLC Media Player NOT found on this PC.";
    brush->SetColor(ToD2D(state.vlcInstalled ? palette_.accentClean : palette_.accentThreat));
    rt->DrawTextW(vlcStatus.c_str(), static_cast<UINT32>(vlcStatus.size()), fontSmallLeft_.Get(),
                  D2D1::RectF(sL, layout_.settingsPanel.bottom - 30.0f, sR, layout_.settingsPanel.bottom - 8.0f), brush);
}

} // namespace drop
