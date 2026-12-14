# Maxim Vita release history

## 0.2.4 — Offline Russian reading and optional voice setup

This release includes the audio and text fixes from the 0.2.2 and 0.2.3 test builds. Install the VPK over your current copy and keep your books and voice data.

### First launch and downloads

- Press X on the welcome screen to use an installed IVONA Maxim voice or download Russian TTS. Press O to read independently without going online. The choice is saved.
- Automatic server checks at launch have been removed. START → Russian TTS now offers installation, verification and repair on demand. Repeat attempts reuse the initialized network services.
- Downloads run in the background. Duplicate jobs are blocked and automatic suspend is deferred during transfers. The installer uses temporary files, checks sizes and SHA-256 hashes, caches verified files and retries failed transfers.
- Voice data stays outside the VPK. Existing installations are detected locally. The app can open books while voice data downloads.

### Settings and independent reading

- START opens Settings from the browser or a book. During speech it requests a pause first.
- Switch between Read aloud and Self-reading. Preserve display preferences, folder selection and existing bookmarks when upgrading.
- X toggles full-screen focus view in self-reading mode. A thin progress bar remains visible.
- Up/Down switches between four text sizes. Square toggles automatic page turns at 15, 30, 45, 60 or 90 seconds.
- Retain up to 128 previous page positions during navigation. Stop at the final page. Display progress, size and timer status while reading.
- Keep the 0.2.3 speech path, including background buffering, direct playback fallback and audio diagnostics. Keep the 0.2.2 text atlas and original font.

### Installation notes

Use a homebrew PS Vita with kubridge active. Copy UTF-8 TXT files into `ux0:books/`. Allow 250 MiB free for optional voice setup. Use trusted Wi-Fi for the HTTP download. The voice runs locally afterward. The VPK retains title ID `MAXM00001` and has APP_VER `02.04`.

## 0.2.3 — Audio startup recovery (test build)

- Changed PCM thread priority to match the working synthesis worker after reports of “Cannot start audio thread”.
- Keep the audio port open and play directly from the synthesis worker if thread creation or startup fails. Direct playback may have gaps.
- Log the failing operation, Vita error code and playback mode. Share output and final drain handling across both modes.

## 0.2.2 — Text rendering recovery (test build)

- Restored the original DejaVu Sans font following missing text in the earlier test build.
- Added a pre-rendered glyph atlas for English, Russian and other common characters, with font fallback for additional glyphs.
- Use matching glyph advances for drawing, truncation and wrapping. Recolor the atlas for dark and light themes.

## 0.2.1 — Voice data setup and audio development

- The public release introduced automatic data downloads and verification.
- Subsequent test work separated IVONA synthesis from audio output and kept the port open across text chunks. A 512-block queue holds about 24 seconds at 22,050 Hz and starts playback after roughly three seconds of buffered audio or at end of input.
- Added temporary CPU clock boosting, 512-byte text chunks, playback-based bookmark updates, rebuffer counts and download diagnostics. Added built-in SHA-256 checks for the three expected engine library downloads.

## 0.2.0 — First public release

- Native PS Vita reader for UTF-8 TXT books with local Russian IVONA Maxim speech and a separate, manually installed data package.
- Folder browsing, adjacent bookmark files, Russian voice sample, screen-off listening, landscape and portrait views, themes, accents and burn-in protection.
