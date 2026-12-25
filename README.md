# Drop — Monochrome Native Downloader & Subtitle Finder (C++20 / Win32 / Direct2D)

Portable Windows desktop popup downloader and VLC subtitle companion built with Win32, Direct2D 1.1, DirectWrite, and WinHTTP.

## Key Features
- **Fixed Monochrome UI (`500×288px` DIP):** Black/white/neutral-gray card with Windows Dark & Light theme synchronization (`AppsUseLightTheme` + `WM_SETTINGCHANGE`) and manual theme toggle.
- **Inline Status Header:** Displays status directly beside `Drop`, plus `[Download | Subtitles]` tab switcher and a 4-row Settings overlay.
- **Liquid Wave Background:** Direct2D 3-layer monochrome sine wave animation (`DrawLiquidWaves`) that pauses its timer when idle.
- **Link Pre-Check & Multi-Stream Downloader:** Uses `HEAD` with browser `User-Agent`, falling back to `GET` `Range: bytes=0-0`; splits range-capable downloads into up to 8 parallel WinHTTP streams with Pause/Resume persistence, or runs a single-stream download.
- **ZIP Range Inspector & Direct VLC Stream:** Reads remote ZIP central directories via HTTP Range requests and streams uncompressed (`Store`) videos directly to installed VLC Media Player over a local Range proxy.
- **Subtitle Finder + বাংলা Auto-Translation:** Searches online `.srt` subtitles or loads local `.srt`/`.vtt`/`.ass` files, translates to UTF-8 BOM বাংলা `.bn.srt`, and applies to running VLC or launches VLC directly.
- **Quarantine Staging Pipeline (Safe Mode):** Downloads to `%LOCALAPPDATA%\Drop\staging\*.part`, runs magic-byte verification and Windows Defender CLI scan (`MpCmdRun.exe -Scan -ScanType 3 -DisableRemediation`), and moves clean files to your chosen folder. Flagged files stay held until you choose **Delete & Clean** or complete double-confirmation **Force Keep**.

## Safety & Disclaimer
- **Verification Limits:** Safe Mode checks common executable header spoofing (`MZ`, `ELF`, `#!`) on media/document extensions and invokes Windows Defender CLI when available. It is not a substitute for full endpoint security software or your own judgment, and toggling Safe Mode off skips checks entirely.
- **Force Keep Responsibility:** Overriding a flagged file requires two steps — clicking **Force Keep** arms **Confirm Keep** (auto-resets after 4.5 seconds), and clicking **Confirm Keep** opens a warning dialog defaulting to **No**. Proceeding moves the file at your sole risk; Drop keeps it marked unverified (`Kept manually — unverified (at your own risk)`) and never treats it as clean or auto-opens it in VLC.
- **No Warranty:** Drop is provided "as is" under the MIT License without warranty of any kind. Only download files and media you have the right to access.
- **Third-Party Endpoints:** Subtitle search and free translation contact external services (`rest.opensubtitles.org`, `clients5.google.com`, `api.mymemory.translated.net`, and optional user-configured Gemini/Groq API endpoints). Drop is not affiliated with those services; availability, accuracy, and rate limits depend on them.

## Build & Test Instructions (Windows / MSVC)
1. Install **Visual Studio 2022/2026** (or Build Tools) with **Desktop development with C++** and **CMake**.
2. Build & run tests:
   ```bat
   build.bat
   ctest --test-dir build -C Release --output-on-failure
   ```
3. Output binary: `build\Release\Drop.exe` (statically linked with `/MT` — single portable `.exe`), installer via `drop_setup.iss` -> `installer\Drop-Setup.exe`.

## Project Layout
- `src/main.cpp` — Entry point, Per-Monitor DPI v2, COM & message loop
- `src/core/` — `types.hpp`, `theme.*` (dark/light palettes), `history.*`, `utf.hpp`, `inflate.hpp`
- `src/net/` — `downloader.*` (link probe + 8-chunk/normal downloader) & `zip_inspector.*` (remote ZIP inspector + VLC HTTP range proxy)
- `src/security/` — `scanner.hpp|cpp` (magic-byte spoof check, Defender CLI scanner, atomic move/cleanup) & `force_keep.hpp` (double-confirmation arm/timeout guard and consent text)
- `src/subtitles/sub_engine.hpp|cpp` — Online `.srt` finder, parser, free বাংলা translator & exporter
- `src/vlc/vlc_launcher.hpp|cpp` — Installed VLC detection, launch & live HTTP subtitle apply
- `src/ui/renderer.hpp|cpp` — Direct2D 1.1 / DirectWrite core, layout, hit-testing, header, liquid waves & vector icons
- `src/ui/renderer_views.cpp` — Downloader body/footer, Subtitle Finder, ZIP Inspector & Settings view rendering
- `src/ui/window.hpp|cpp` — Borderless rounded Win32 host, lifecycle, theme sync, persistence & message loop
- `src/ui/window_helpers.hpp` — Shared window constants, timer IDs, clipboard & URL utilities
- `src/ui/window_workers.cpp` — Async download, scan, VLC, subtitle & ZIP worker orchestration
- `src/ui/window_input.cpp` — Click/drag/wheel/keyboard handlers and Force Keep double-confirmation flow
- `tests/drop_tests.cpp` — Native Direct2D offscreen render, HitTest, `ForceKeepGuard` & engine checks (`DropTests`)

## License
Licensed under the [MIT License](LICENSE).
