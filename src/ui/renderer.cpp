#include "ui/renderer.hpp"
#include <algorithm>
#include <cmath>

namespace drop {

namespace {
constexpr float kPi = 3.14159265358979323846f;

bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

std::wstring GetInlineStatusText(const RenderState& s) {
    if (s.settingsOverlayOpen) return L"Settings";
    if (s.zipOverlayOpen) return L"ZIP Range Inspector";
    if (s.appMode == AppMode::Subtitles) {
        if (!s.subStatusText.empty()) return s.subStatusText;
        if (s.subTranslating) return L"Translating to বাংলা...";
        if (s.subSearching) return L"Searching OpenSubtitles...";
        if (s.vlcLiveConnected) return L"Live VLC connected";
        return s.vlcInstalled ? L"VLC ready" : L"VLC not installed";
    }
    switch (s.stage) {
        case AppStage::Idle:        return L"Ready for link";
        case AppStage::Checking:    return L"Checking link...";
        case AppStage::Ready:
            if (s.linkInfo.isVideo) return L"Video ready";
            if (s.linkInfo.isZip)   return L"ZIP ready";
            return L"Link ready";
        case AppStage::Downloading: return s.mode == DownloadMode::Chunk ? L"Chunk downloading..." : L"Downloading...";
        case AppStage::Paused:      return L"Paused";
        case AppStage::Scanning:    return L"Scanning in Temp...";
        case AppStage::Clean:
            if (s.scanOutcome.keptAtUserRisk) return L"Kept (unverified)";
            return L"Saved to " + (s.downloadFolderName.empty() ? L"Downloads" : s.downloadFolderName);
        case AppStage::Threat:
            return s.forceKeepArmed ? L"Confirm override?" : L"Threat detected";
        case AppStage::Error:       return L"Failed";
    }
    return L"";
}
} // namespace

D2D1_COLOR_F Renderer::ToD2D(const ThemePalette::Color& c, float alphaMul) {
    return D2D1::ColorF(c.r, c.g, c.b, std::clamp(c.a * alphaMul, 0.0f, 1.0f));
}

bool Renderer::Initialize(HWND hwnd, float dpi) {
    hwnd_ = hwnd;
    dpi_ = dpi;

    D2D1_FACTORY_OPTIONS opts{};
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &opts, &d2dFactory_))) {
        return false;
    }
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }

    auto makeFont = [&](const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight,
                        DWRITE_TEXT_ALIGNMENT align, Microsoft::WRL::ComPtr<IDWriteTextFormat>& out) {
        dwrite_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                  DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &out);
        if (out) {
            out->SetTextAlignment(align);
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis;
            dwrite_->CreateEllipsisTrimmingSign(out.Get(), &ellipsis);
            out->SetTrimming(&trim, ellipsis.Get());
        }
    };

    makeFont(L"Segoe UI Variable Display", 15.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,  fontBrand_);
    makeFont(L"Segoe UI Variable Text",    11.5f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING,  fontStatus_);
    makeFont(L"Segoe UI Variable Text",    13.0f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING,  fontBody_);
    makeFont(L"Segoe UI Variable Text",    13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,  fontBodyBold_);
    makeFont(L"Segoe UI Variable Text",    11.5f, DWRITE_FONT_WEIGHT_MEDIUM,    DWRITE_TEXT_ALIGNMENT_CENTER,   fontSmall_);
    makeFont(L"Segoe UI Variable Text",    11.5f, DWRITE_FONT_WEIGHT_MEDIUM,    DWRITE_TEXT_ALIGNMENT_LEADING,  fontSmallLeft_);
    makeFont(L"Segoe UI Variable Text",    11.5f, DWRITE_FONT_WEIGHT_MEDIUM,    DWRITE_TEXT_ALIGNMENT_TRAILING, fontSmallRight_);
    makeFont(L"Segoe UI Variable Display", 22.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, fontMetric_);

    return CreateDeviceResources(hwnd);
}

bool Renderer::CreateDeviceResources(HWND hwnd) {
    if (rt_) return true;

    RECT rc{};
    GetClientRect(hwnd, &rc);
    UINT wPx = std::max<UINT>(1, static_cast<UINT>(rc.right - rc.left));
    UINT hPx = std::max<UINT>(1, static_cast<UINT>(rc.bottom - rc.top));
    viewW_ = static_cast<float>(wPx) * 96.0f / std::max(96.0f, dpi_);
    viewH_ = static_cast<float>(hPx) * 96.0f / std::max(96.0f, dpi_);

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties();
    rtProps.dpiX = dpi_;
    rtProps.dpiY = dpi_;

    HRESULT hr = d2dFactory_->CreateHwndRenderTarget(
        rtProps,
        D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(wPx, hPx), D2D1_PRESENT_OPTIONS_NONE),
        &rt_
    );
    if (FAILED(hr)) return false;

    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    hr = rt_->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f), &brush_);
    return SUCCEEDED(hr);
}

void Renderer::DiscardDeviceResources() {
    brush_.Reset();
    rt_.Reset();
}

void Renderer::Resize(UINT widthPx, UINT heightPx, float dpi) {
    dpi_ = dpi;
    UINT w = std::max<UINT>(1, widthPx);
    UINT h = std::max<UINT>(1, heightPx);
    viewW_ = static_cast<float>(w) * 96.0f / std::max(96.0f, dpi_);
    viewH_ = static_cast<float>(h) * 96.0f / std::max(96.0f, dpi_);
    if (rt_) {
        rt_->SetDpi(dpi_, dpi_);
        rt_->Resize(D2D1::SizeU(w, h));
    }
}

void Renderer::UpdateLayout(const RenderState& state) {
    ComputeLayout(state);
}

void Renderer::SetPalette(const ThemePalette& palette) {
    palette_ = palette;
}

void Renderer::ComputeLayout(const RenderState& state) const {
    const float W = viewW_;
    const float H = viewH_;
    const float pad = 18.0f;

    layout_.closeBtn    = D2D1::RectF(W - pad - 26.0f, 14.0f, W - pad, 40.0f);
    layout_.minimizeBtn = D2D1::RectF(W - pad - 56.0f, 14.0f, W - pad - 30.0f, 40.0f);
    layout_.settingsBtn = D2D1::RectF(W - pad - 88.0f, 14.0f, W - pad - 60.0f, 40.0f);

    float pillW = 156.0f;
    float pillLeft = std::max(216.0f, W - pad - 96.0f - pillW);
    layout_.modeDownloadTab  = D2D1::RectF(pillLeft + 3.0f,  16.0f, pillLeft + 77.0f,  38.0f);
    layout_.modeSubtitlesTab = D2D1::RectF(pillLeft + 77.0f, 16.0f, pillLeft + 153.0f, 38.0f);

    layout_.urlInput = D2D1::RectF(pad, 62.0f, W - pad, 104.0f);
    layout_.pasteBtn = D2D1::RectF(W - pad - 58.0f, 69.0f, W - pad - 7.0f, 97.0f);
    layout_.clearUrlBtn = D2D1::RectF(W - pad - 86.0f, 69.0f, W - pad - 62.0f, 97.0f);

    const float footY1 = H - 52.0f;
    const float footY2 = H - 18.0f;
    bool hasSpecialAction = (state.stage == AppStage::Ready && (state.linkInfo.isVideo || state.linkInfo.isZip));

    if (hasSpecialAction) {
        layout_.modeChunkBtn  = D2D1::RectF(pad + 3.0f,   footY1 + 3.0f, pad + 56.0f,  footY2 - 3.0f);
        layout_.modeNormalBtn = D2D1::RectF(pad + 58.0f,  footY1 + 3.0f, pad + 114.0f, footY2 - 3.0f);
        layout_.safeToggleBtn = D2D1::RectF(pad + 120.0f, footY1, pad + 174.0f, footY2);
        layout_.folderBtn     = D2D1::RectF(pad + 180.0f, footY1, pad + 260.0f, footY2);
        layout_.secondaryBtn  = D2D1::RectF(W - pad - 196.0f, footY1, W - pad - 102.0f, footY2);
        layout_.primaryBtn    = D2D1::RectF(W - pad - 96.0f,  footY1, W - pad,          footY2);
    } else {
        layout_.modeChunkBtn  = D2D1::RectF(pad + 3.0f,   footY1 + 3.0f, pad + 64.0f,  footY2 - 3.0f);
        layout_.modeNormalBtn = D2D1::RectF(pad + 66.0f,  footY1 + 3.0f, pad + 129.0f, footY2 - 3.0f);
        layout_.safeToggleBtn = D2D1::RectF(pad + 138.0f, footY1, pad + 200.0f, footY2);
        layout_.folderBtn     = D2D1::RectF(pad + 208.0f, footY1, pad + 310.0f, footY2);
        layout_.primaryBtn    = D2D1::RectF(W - pad - 116.0f, footY1, W - pad, footY2);
        layout_.secondaryBtn  = D2D1::RectF(W - pad - 234.0f, footY1, W - pad - 124.0f, footY2);
    }
    layout_.dlCancelBtn  = D2D1::RectF(W - pad - 184.0f, footY1, W - pad - 104.0f, footY2);
    layout_.dlPauseBtn   = D2D1::RectF(W - pad - 96.0f,  footY1, W - pad,          footY2);

    layout_.subSearchBtn  = D2D1::RectF(W - pad - 82.0f, 52.0f, W - pad, 86.0f);
    layout_.subQueryInput = D2D1::RectF(pad, 52.0f, layout_.subSearchBtn.left - 8.0f, 86.0f);
    layout_.subClearBtn   = D2D1::RectF(layout_.subQueryInput.right - 28.0f, 57.0f, layout_.subQueryInput.right - 4.0f, 81.0f);

    layout_.subLangBanglaBtn = D2D1::RectF(pad + 3.0f,   95.0f, pad + 82.0f,  115.0f);
    layout_.subLangEngBtn    = D2D1::RectF(pad + 84.0f,  95.0f, pad + 148.0f, 115.0f);
    layout_.subBrowseSrtBtn  = D2D1::RectF(pad + 156.0f, 92.0f, pad + 240.0f, 118.0f);

    float rowTop = 128.0f;
    for (int i = 0; i < kSubVisibleRows; ++i) {
        layout_.subApplyBtns[i] = D2D1::RectF(W - pad - 104.0f, rowTop + i * 33.0f + 3.0f,
                                              W - pad - 6.0f,   rowTop + i * 33.0f + 26.0f);
    }

    const float subFootY1 = H - 46.0f;
    const float subFootY2 = H - 16.0f;
    layout_.subPlayVlcBtn     = D2D1::RectF(W - pad - 98.0f,  subFootY1, W - pad,          subFootY2);
    layout_.subSaveBtn        = D2D1::RectF(W - pad - 178.0f, subFootY1, W - pad - 104.0f, subFootY2);
    layout_.subChooseVideoBtn = D2D1::RectF(W - pad - 258.0f, subFootY1, W - pad - 184.0f, subFootY2);

    layout_.zipPanel = D2D1::RectF(pad, 48.0f, W - pad, H - 14.0f);
    layout_.zipCloseBtn = D2D1::RectF(layout_.zipPanel.right - 68.0f, layout_.zipPanel.top + 8.0f,
                                      layout_.zipPanel.right - 12.0f, layout_.zipPanel.top + 32.0f);
    float zTop = layout_.zipPanel.top + 42.0f;
    for (int i = 0; i < kZipVisibleRows; ++i) {
        layout_.zipActionBtns[i] = D2D1::RectF(layout_.zipPanel.right - 106.0f, zTop + i * 33.0f + 2.0f,
                                               layout_.zipPanel.right - 12.0f,  zTop + i * 33.0f + 26.0f);
    }

    layout_.settingsPanel = D2D1::RectF(pad, 48.0f, W - pad, H - 14.0f);
    layout_.setCloseBtn = D2D1::RectF(layout_.settingsPanel.right - 68.0f, layout_.settingsPanel.top + 8.0f,
                                      layout_.settingsPanel.right - 12.0f, layout_.settingsPanel.top + 32.0f);

    float sR = layout_.settingsPanel.right - 14.0f;
    float y0 = layout_.settingsPanel.top + 42.0f;
    float rowStep = 36.0f;
    auto mkRightBtn = [&](int row, float w) {
        float y = y0 + row * rowStep;
        return D2D1::RectF(sR - w, y, sR, y + 26.0f);
    };

    layout_.setLiveSyncBtn    = mkRightBtn(0, 146.0f);
    layout_.setForceThemeBtn  = mkRightBtn(1, 146.0f);
    layout_.setFolderBtn      = mkRightBtn(2, 146.0f);
    layout_.setDefaultLangBtn = mkRightBtn(3, 146.0f);
}

HitTarget Renderer::HitTest(float x, float y, const RenderState& state) const {
    ComputeLayout(state);

    if (PtInRectF(layout_.closeBtn, x, y))         return HitTarget::CloseBtn;
    if (PtInRectF(layout_.minimizeBtn, x, y))      return HitTarget::MinimizeBtn;
    if (PtInRectF(layout_.settingsBtn, x, y))      return HitTarget::SettingsBtn;
    if (PtInRectF(layout_.modeDownloadTab, x, y))  return HitTarget::ModeDownloadTab;
    if (PtInRectF(layout_.modeSubtitlesTab, x, y)) return HitTarget::ModeSubtitlesTab;

    if (state.settingsOverlayOpen) {
        if (PtInRectF(layout_.setCloseBtn, x, y))       return HitTarget::SetCloseBtn;
        if (PtInRectF(layout_.setLiveSyncBtn, x, y))    return HitTarget::SetLiveSyncBtn;
        if (PtInRectF(layout_.setForceThemeBtn, x, y))  return HitTarget::SetForceThemeBtn;
        if (PtInRectF(layout_.setFolderBtn, x, y))      return HitTarget::SetFolderBtn;
        if (PtInRectF(layout_.setDefaultLangBtn, x, y)) return HitTarget::SetDefaultLangBtn;
        return (y < 48.0f) ? HitTarget::DragArea : HitTarget::None;
    }

    if (state.zipOverlayOpen) {
        if (PtInRectF(layout_.zipCloseBtn, x, y)) return HitTarget::ZipCloseBtn;
        for (int i = 0; i < kZipVisibleRows; ++i) {
            if (static_cast<size_t>(state.zipScrollOffset + i) < state.zipEntries.size() &&
                PtInRectF(layout_.zipActionBtns[i], x, y)) {
                return static_cast<HitTarget>(static_cast<int>(HitTarget::ZipActionItem0) + i);
            }
        }
        return (y < 48.0f) ? HitTarget::DragArea : HitTarget::None;
    }

    if (state.appMode == AppMode::Subtitles) {
        if (!state.subQueryText.empty() && PtInRectF(layout_.subClearBtn, x, y)) return HitTarget::SubClearBtn;
        if (PtInRectF(layout_.subQueryInput, x, y))     return HitTarget::SubQueryInput;
        if (PtInRectF(layout_.subSearchBtn, x, y))      return HitTarget::SubSearchBtn;
        if (PtInRectF(layout_.subLangBanglaBtn, x, y))  return HitTarget::SubLangBanglaBtn;
        if (PtInRectF(layout_.subLangEngBtn, x, y))     return HitTarget::SubLangEngBtn;
        if (PtInRectF(layout_.subBrowseSrtBtn, x, y))   return HitTarget::SubBrowseSrtBtn;
        if (PtInRectF(layout_.subChooseVideoBtn, x, y)) return HitTarget::SubChooseVideoBtn;
        if (PtInRectF(layout_.subSaveBtn, x, y))        return HitTarget::SubSaveBtn;
        if (PtInRectF(layout_.subPlayVlcBtn, x, y))     return HitTarget::SubPlayVlcBtn;
        for (int i = 0; i < kSubVisibleRows; ++i) {
            if (static_cast<size_t>(state.subScrollOffset + i) < state.onlineSubs.size() &&
                PtInRectF(layout_.subApplyBtns[i], x, y)) {
                return static_cast<HitTarget>(static_cast<int>(HitTarget::SubApplyRow0) + i);
            }
        }
        return (y < 48.0f) ? HitTarget::DragArea : HitTarget::None;
    }

    if (state.stage == AppStage::Idle || state.stage == AppStage::Ready || state.stage == AppStage::Error) {
        if (!state.urlText.empty() && PtInRectF(layout_.clearUrlBtn, x, y)) return HitTarget::ClearUrlBtn;
        if (PtInRectF(layout_.pasteBtn, x, y))      return HitTarget::PasteBtn;
        if (PtInRectF(layout_.urlInput, x, y))      return HitTarget::UrlInput;
        if (PtInRectF(layout_.modeChunkBtn, x, y))  return HitTarget::ModeChunkBtn;
        if (PtInRectF(layout_.modeNormalBtn, x, y)) return HitTarget::ModeNormalBtn;
        if (PtInRectF(layout_.safeToggleBtn, x, y)) return HitTarget::SafeToggleBtn;
        if (PtInRectF(layout_.folderBtn, x, y))     return HitTarget::FolderBtn;
        if (PtInRectF(layout_.primaryBtn, x, y))    return HitTarget::PrimaryActionBtn;
        if (state.stage == AppStage::Ready && (state.linkInfo.isVideo || state.linkInfo.isZip) &&
            PtInRectF(layout_.secondaryBtn, x, y)) {
            return HitTarget::SecondaryActionBtn;
        }
    } else if (state.stage == AppStage::Checking) {
        if (PtInRectF(layout_.primaryBtn, x, y)) return HitTarget::PrimaryActionBtn;
    } else if (state.stage == AppStage::Downloading || state.stage == AppStage::Paused) {
        if (PtInRectF(layout_.dlPauseBtn, x, y))  return HitTarget::DlPauseBtn;
        if (PtInRectF(layout_.dlCancelBtn, x, y)) return HitTarget::DlCancelBtn;
    } else if (state.stage == AppStage::Clean || state.stage == AppStage::Threat) {
        if (PtInRectF(layout_.primaryBtn, x, y))   return HitTarget::PrimaryActionBtn;
        if (PtInRectF(layout_.secondaryBtn, x, y)) return HitTarget::SecondaryActionBtn;
    }

    return HitTarget::DragArea;
}

void Renderer::Render(const RenderState& state) {
    if (!CreateDeviceResources(hwnd_)) return;
    DrawScene(rt_.Get(), brush_.Get(), state);
    HRESULT hr = rt_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) DiscardDeviceResources();
}

void Renderer::RenderToDC(HDC hdc, const RECT& rect, const RenderState& state) {
    if (!d2dFactory_ || !hdc) return;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
        dpi_, dpi_
    );
    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> dcRt;
    if (FAILED(d2dFactory_->CreateDCRenderTarget(&props, &dcRt))) return;
    if (FAILED(dcRt->BindDC(hdc, &rect))) return;

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> dcBrush;
    if (FAILED(dcRt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f), &dcBrush))) return;

    dcRt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    dcRt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    DrawScene(dcRt.Get(), dcBrush.Get(), state);
    dcRt->EndDraw();
}

void Renderer::RenderToTarget(ID2D1RenderTarget* rt, const RenderState& state) {
    if (!rt) return;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;
    if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f), &b))) return;
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    DrawScene(rt, b.Get(), state);
    rt->EndDraw();
}

void Renderer::DrawScene(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const RenderState& state) {
    ComputeLayout(state);

    rt->BeginDraw();
    rt->Clear(ToD2D(palette_.bg));

    if (state.appMode == AppMode::Download && state.waveOpacity > 0.005f &&
        !state.settingsOverlayOpen && !state.zipOverlayOpen) {
        DrawLiquidWaves(rt, brush, state);
    }

    DrawHeader(rt, brush, state);

    if (state.settingsOverlayOpen) {
        DrawSettingsOverlay(rt, brush, state);
    } else if (state.zipOverlayOpen) {
        DrawZipOverlay(rt, brush, state);
    } else if (state.appMode == AppMode::Subtitles) {
        DrawSubtitleFinderView(rt, brush, state);
    } else {
        DrawDownloaderBody(rt, brush, state);
        DrawDownloaderFooter(rt, brush, state);
    }
}

void Renderer::DrawLiquidWaves(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const RenderState& state) {
    const float W = viewW_;
    const float H = viewH_;
    float level = std::clamp(state.visualProgress, 0.0f, 1.0f);
    float baseY = H + 10.0f - level * (H + 16.0f);
    float edgeDamp = std::sin(std::clamp(level, 0.03f, 0.97f) * kPi);
    float baseAmp = (state.mode == DownloadMode::Chunk ? 8.5f : 5.5f) * (0.45f + 0.55f * edgeDamp);
    float speedMul = (state.mode == DownloadMode::Chunk) ? 2.8f : 1.75f;

    struct WaveSpec { ThemePalette::Color color; float ampMul; float freq; float speed; float phase; float yOff; };
    WaveSpec layers[3] = {
        { palette_.waveBack,  1.15f, 0.0155f, speedMul * 0.72f, 0.0f, -6.0f },
        { palette_.waveMid,   0.95f, 0.0195f, -speedMul * 0.95f, 1.8f, -2.0f },
        { palette_.waveFront, 0.80f, 0.0235f, speedMul * 1.25f, 3.5f,  2.0f },
    };

    constexpr int kSteps = 32;
    const float dx = W / static_cast<float>(kSteps);
    Microsoft::WRL::ComPtr<ID2D1Factory> factory;
    rt->GetFactory(&factory);
    if (!factory) return;

    for (const auto& layer : layers) {
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
        if (FAILED(factory->CreatePathGeometry(&path))) continue;
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(path->Open(&sink))) continue;

        float amp = baseAmp * layer.ampMul;
        float t = state.timeSec * layer.speed + layer.phase;
        sink->BeginFigure(D2D1::Point2F(0.0f, baseY + layer.yOff + std::sin(t) * amp), D2D1_FIGURE_BEGIN_FILLED);
        for (int i = 1; i <= kSteps; ++i) {
            float x = static_cast<float>(i) * dx;
            float y = baseY + layer.yOff + std::sin(x * layer.freq + t) * amp +
                      std::cos(x * layer.freq * 0.55f - t * 0.7f) * (amp * 0.35f);
            sink->AddLine(D2D1::Point2F(x, y));
        }
        sink->AddLine(D2D1::Point2F(W, H + 4.0f));
        sink->AddLine(D2D1::Point2F(0.0f, H + 4.0f));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();

        brush->SetColor(ToD2D(layer.color, state.waveOpacity));
        rt->FillGeometry(path.Get(), brush);
    }
}

void Renderer::DrawHeader(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const RenderState& state) {
    const float pad = 20.0f;
    DrawDropLogo(rt, brush, pad + 7.5f, 27.0f, 14.0f, ToD2D(palette_.textPrimary));

    brush->SetColor(ToD2D(palette_.textPrimary));
    D2D1_RECT_F brandRect = D2D1::RectF(pad + 19.0f, 13.0f, pad + 64.0f, 41.0f);
    rt->DrawTextW(L"Drop", 4, fontBrand_.Get(), brandRect, brush);

    ThemePalette::Color dotCol = palette_.textMuted;
    if (state.stage == AppStage::Ready || state.stage == AppStage::Downloading || state.stage == AppStage::Scanning ||
        (state.appMode == AppMode::Subtitles && (state.vlcLiveConnected || state.subHasLoaded))) {
        dotCol = palette_.accentClean;
    } else if (state.stage == AppStage::Clean) {
        dotCol = state.scanOutcome.keptAtUserRisk ? palette_.accentWarn : palette_.accentClean;
    } else if (state.stage == AppStage::Threat) {
        dotCol = state.forceKeepArmed ? palette_.accentWarn : palette_.accentThreat;
    } else if (state.stage == AppStage::Error ||
               (state.appMode == AppMode::Subtitles && !state.vlcInstalled)) {
        dotCol = palette_.accentThreat;
    }

    float pulse = 1.0f;
    if (state.stage == AppStage::Checking || state.stage == AppStage::Downloading || state.stage == AppStage::Scanning ||
        state.subSearching || state.subTranslating) {
        pulse = 0.50f + 0.50f * std::sin(state.timeSec * 5.0f);
        dotCol = palette_.textPrimary;
    }
    brush->SetColor(ToD2D(dotCol, pulse));
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(pad + 64.0f, 27.5f), 2.7f, 2.7f), brush);

    std::wstring status = GetInlineStatusText(state);
    float statusMaxX = layout_.modeDownloadTab.left - 12.0f;
    if (statusMaxX > pad + 74.0f) {
        brush->SetColor(ToD2D(palette_.textSecondary));
        D2D1_RECT_F statusRect = D2D1::RectF(pad + 73.0f, 13.0f, statusMaxX, 41.0f);
        rt->DrawTextW(status.c_str(), static_cast<UINT32>(status.size()), fontStatus_.Get(), statusRect, brush);
    }

    D2D1_RECT_F segBg = D2D1::RectF(layout_.modeDownloadTab.left - 3.0f, layout_.modeDownloadTab.top - 3.0f,
                                    layout_.modeSubtitlesTab.right + 3.0f, layout_.modeSubtitlesTab.bottom + 3.0f);
    brush->SetColor(ToD2D(palette_.surface));
    rt->FillRoundedRectangle(D2D1::RoundedRect(segBg, 9.0f, 9.0f), brush);

    D2D1_RECT_F activeTab = (state.appMode == AppMode::Download) ? layout_.modeDownloadTab : layout_.modeSubtitlesTab;
    brush->SetColor(ToD2D(palette_.pillActiveBg));
    rt->FillRoundedRectangle(D2D1::RoundedRect(activeTab, 6.5f, 6.5f), brush);

    brush->SetColor(ToD2D(state.appMode == AppMode::Download ? palette_.pillActiveText : palette_.textSecondary));
    rt->DrawTextW(L"Download", 8, fontSmall_.Get(), layout_.modeDownloadTab, brush);
    brush->SetColor(ToD2D(state.appMode == AppMode::Subtitles ? palette_.pillActiveText : palette_.textSecondary));
    rt->DrawTextW(L"Subtitles", 9, fontSmall_.Get(), layout_.modeSubtitlesTab, brush);

    if (state.hovered == HitTarget::SettingsBtn || state.settingsOverlayOpen) {
        brush->SetColor(ToD2D(palette_.surfaceHover));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.settingsBtn, 7.0f, 7.0f), brush);
    }
    DrawGearIcon(rt, brush,
                 (layout_.settingsBtn.left + layout_.settingsBtn.right) * 0.5f,
                 (layout_.settingsBtn.top + layout_.settingsBtn.bottom) * 0.5f,
                 12.5f,
                 ToD2D((state.hovered == HitTarget::SettingsBtn || state.settingsOverlayOpen) ? palette_.textPrimary : palette_.textSecondary));

    if (state.hovered == HitTarget::MinimizeBtn) {
        brush->SetColor(ToD2D(palette_.surfaceHover));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.minimizeBtn, 7.0f, 7.0f), brush);
    }
    brush->SetColor(ToD2D(state.hovered == HitTarget::MinimizeBtn ? palette_.textPrimary : palette_.textSecondary));
    float mx = (layout_.minimizeBtn.left + layout_.minimizeBtn.right) * 0.5f;
    float my = (layout_.minimizeBtn.top + layout_.minimizeBtn.bottom) * 0.5f;
    rt->DrawLine(D2D1::Point2F(mx - 5.0f, my), D2D1::Point2F(mx + 5.0f, my), brush, 1.5f);

    if (state.hovered == HitTarget::CloseBtn) {
        brush->SetColor(ToD2D(palette_.surfaceHover));
        rt->FillRoundedRectangle(D2D1::RoundedRect(layout_.closeBtn, 7.0f, 7.0f), brush);
    }
    brush->SetColor(ToD2D(state.hovered == HitTarget::CloseBtn ? palette_.textPrimary : palette_.textSecondary));
    float cx = (layout_.closeBtn.left + layout_.closeBtn.right) * 0.5f;
    float cy = (layout_.closeBtn.top + layout_.closeBtn.bottom) * 0.5f;
    rt->DrawLine(D2D1::Point2F(cx - 4.5f, cy - 4.5f), D2D1::Point2F(cx + 4.5f, cy + 4.5f), brush, 1.5f);
    rt->DrawLine(D2D1::Point2F(cx + 4.5f, cy - 4.5f), D2D1::Point2F(cx - 4.5f, cy + 4.5f), brush, 1.5f);
}

void Renderer::DrawDropLogo(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, float cx, float cy, float size, D2D1_COLOR_F color) {
    float r = size * 0.5f;
    Microsoft::WRL::ComPtr<ID2D1Factory> factory;
    rt->GetFactory(&factory);
    if (!factory) return;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    if (FAILED(factory->CreatePathGeometry(&path))) return;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(&sink))) return;

    sink->BeginFigure(D2D1::Point2F(cx, cy - r), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(cx + r * 0.35f, cy - r * 0.45f), D2D1::Point2F(cx + r * 0.85f, cy + r * 0.05f), D2D1::Point2F(cx + r * 0.72f, cy + r * 0.48f)));
    sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(cx + r * 0.55f, cy + r * 1.05f), D2D1::Point2F(cx - r * 0.55f, cy + r * 1.05f), D2D1::Point2F(cx - r * 0.72f, cy + r * 0.48f)));
    sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(cx - r * 0.85f, cy + r * 0.05f), D2D1::Point2F(cx - r * 0.35f, cy - r * 0.45f), D2D1::Point2F(cx, cy - r)));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    brush->SetColor(color);
    rt->FillGeometry(path.Get(), brush);
}

void Renderer::DrawShieldIcon(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, float cx, float cy, float size, D2D1_COLOR_F color, bool filled) {
    float r = size * 0.5f;
    Microsoft::WRL::ComPtr<ID2D1Factory> factory;
    rt->GetFactory(&factory);
    if (!factory) return;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    if (FAILED(factory->CreatePathGeometry(&path))) return;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(&sink))) return;
    sink->BeginFigure(D2D1::Point2F(cx, cy - r), filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddLine(D2D1::Point2F(cx + r * 0.82f, cy - r * 0.55f));
    sink->AddLine(D2D1::Point2F(cx + r * 0.72f, cy + r * 0.30f));
    sink->AddLine(D2D1::Point2F(cx, cy + r));
    sink->AddLine(D2D1::Point2F(cx - r * 0.72f, cy + r * 0.30f));
    sink->AddLine(D2D1::Point2F(cx - r * 0.82f, cy - r * 0.55f));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    brush->SetColor(color);
    if (filled) rt->FillGeometry(path.Get(), brush);
    else rt->DrawGeometry(path.Get(), brush, 1.5f);
}

void Renderer::DrawFolderIcon(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, float cx, float cy, float size, D2D1_COLOR_F color) {
    float r = size * 0.5f;
    Microsoft::WRL::ComPtr<ID2D1Factory> factory;
    rt->GetFactory(&factory);
    if (!factory) return;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    if (FAILED(factory->CreatePathGeometry(&path))) return;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(&sink))) return;
    sink->BeginFigure(D2D1::Point2F(cx - r, cy - r * 0.65f), D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddLine(D2D1::Point2F(cx - r * 0.2f, cy - r * 0.65f));
    sink->AddLine(D2D1::Point2F(cx, cy - r * 0.35f));
    sink->AddLine(D2D1::Point2F(cx + r, cy - r * 0.35f));
    sink->AddLine(D2D1::Point2F(cx + r, cy + r * 0.72f));
    sink->AddLine(D2D1::Point2F(cx - r, cy + r * 0.72f));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    brush->SetColor(color);
    rt->DrawGeometry(path.Get(), brush, 1.3f);
}

void Renderer::DrawCheckIcon(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, float cx, float cy, float size, D2D1_COLOR_F color) {
    float r = size * 0.5f;
    brush->SetColor(color);
    rt->DrawLine(D2D1::Point2F(cx - r * 0.65f, cy + r * 0.05f), D2D1::Point2F(cx - r * 0.12f, cy + r * 0.58f), brush, 2.2f);
    rt->DrawLine(D2D1::Point2F(cx - r * 0.12f, cy + r * 0.58f), D2D1::Point2F(cx + r * 0.72f, cy - r * 0.50f), brush, 2.2f);
}

void Renderer::DrawWarningIcon(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, float cx, float cy, float size, D2D1_COLOR_F color) {
    float r = size * 0.5f;
    brush->SetColor(color);
    rt->DrawLine(D2D1::Point2F(cx, cy - r * 0.65f), D2D1::Point2F(cx, cy + r * 0.15f), brush, 2.2f);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + r * 0.55f), 1.4f, 1.4f), brush);
}

void Renderer::DrawGearIcon(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, float cx, float cy, float size, D2D1_COLOR_F color) {
    float r = size * 0.34f;
    float outerR = size * 0.50f;
    brush->SetColor(color);
    rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush, 1.5f);
    for (int i = 0; i < 6; ++i) {
        float ang = static_cast<float>(i) * (kPi / 3.0f);
        float c = std::cos(ang);
        float s = std::sin(ang);
        rt->DrawLine(D2D1::Point2F(cx + c * (r * 0.85f), cy + s * (r * 0.85f)),
                     D2D1::Point2F(cx + c * outerR, cy + s * outerR), brush, 1.6f);
    }
}

} // namespace drop
