# Maxim Vita 0.2.1 — experimental offline reader

A native PS Vita reader and Android ARM32 IVONA compatibility prototype.
This is a test build, not a confirmed working Vita speech port. It does not
use Parroglott's ARM64 engine, a cloud service, or prerecorded book audio.
The Vita program has no network client; network socket creation by the engine
returns ENETDOWN.

## Install

1. A homebrew-enabled Vita with the **kubridge kernel plugin** installed and
   active is required. The plugin is not bundled. If it is not installed,
   install it using its upstream instructions and reboot before launching.
   Upstream: https://github.com/TheOfficialFloW/kubridge
2. Install `MaximVita-0.2.1-reader.vpk` with VitaShell.
3. Extract `MaximVita-0.1.0-data.zip` into `ux0:data/`. The resulting engine
   path must be `ux0:data/maxim/voice/libttsivonavoice.so`.
   Or Data folder must auto-download from internet.
4. Copy UTF-8 TXT files into `ux0:books/` or its subfolders.
   To keep using existing books in `ux0:data/maxim/books/`, select that folder
   from Settings. The existing `.pos` bookmarks will be read there.
5. Launch Maxim Reader. Press Square in the book browser for the Russian voice
   sample. Press X on a book to open it and X again to read aloud.
6. If speech fails, send `ux0:data/maxim/run.log` and any new Vita crash dump.

## Controls

- **Book browser** — D-pad selects, X opens, Circle goes up one folder,
  Square plays the speech sample, Start opens Settings.
- **Reading** — X starts speech, Triangle pauses and saves your place,
  Left/Right moves through the text, Circle saves and closes the book.
- **Settings** — Use Up/Down to select a setting and Left/Right to change it.
  On Book folder, X opens the picker. X enters a subfolder, Square chooses the
  current folder, L/R switches between accessible ux0 and uma0 mounts, and
  Start cancels.
- **Display** — Select switches the screen off or on. Speech continues with
  the display off and automatic suspend is deferred while reading aloud.
  Triangle still pauses speech with the display off.

Reading progress is stored beside each TXT in its own `.pos` file. When
paused mid-paragraph, reading resumes at the start of the interrupted chunk.
Books are streamed with an 8 KiB preview and a 4 KiB speech buffer. A 5 MB
book does not need a 5 MB allocation. Display preferences persist across
launches. Portrait rotates the UI and directional controls together. Burn-in
protection shifts the full UI by up to two pixels every 45 seconds when enabled.

## Implementation and limits

- Native C/VitaSDK UI with a bundled DejaVu Sans font for Cyrillic.
- A single speech worker and small PCM buffers; original Maxim data stays local.
- Native ARM32 IVONA code is loaded through kubridge and an adapted ELF loader.
  This is an ARM compatibility port, not static translation of Parroglott.
- Uses the supplied `ivona.tts_1.0.0.0c.apk` certificate through the normal
  IVONA certificate API. Certificate validation is not bypassed.
- Android `stat`, `mmap`, thread-local data, mutexes and floating-point calling
  conventions have explicit adapters. Unimplemented calls stop with a named
  log message instead of returning fake success.
- mmap currently copies whole files into RAM. The voice database alone takes
  approximately 197 MiB. This prototype requests a 256 MiB newlib heap and
  the expanded application memory setting. RAM and real-time speed have not
  been measured on hardware; further memory work may be necessary.
- TLS/once adapters assume that all engine execution stays on the one worker.
- 0.2.0 has not been tested on Vita hardware. Earlier device logs confirmed voice
  initialization, but successful speech playback has yet to be verified.

## Build

Tested with VitaSDK 2026.08 (GCC 15.2.0), CMake, and packages:
`kubridge libvita2d freetype libpng zlib bzip2 libjpeg-turbo`.

```sh
export VITASDK=/absolute/path/to/vitasdk
export PATH="$VITASDK/bin:$PATH"
cmake -S . -B build
cmake --build build -j4
```

Prepare data from the original user-supplied archives:

```sh
python3 tools/prepare_data.py rus.rus.maxim.zip ivona.tts_1.0.0.0c.apk output/voice
```

This extractor accepts the specific supplied proxy version. It reproduces
its normal embedded-certificate decoding; it does not download assets.
Proprietary IVONA binaries/data are separate from this source archive.

## Host validation

`tools/probe_engine.py` executes the real ARM32 engine with Unicorn and a
small host ABI adapter. Install `unicorn pyelftools` to run it:

```sh
python3 tools/probe_engine.py /path/to/prepared/voice
```

The host adapter deliberately stops at an unsupported operation. It is a
research tool, not the Vita runtime and not a performance benchmark. See
`VALIDATION.md` for the actual result of this build.

## Credits

ELF loader adapted from Andy Nguyen / TheOfficialFloW's MIT-licensed
`gtasa_vita`, commit `96941714673c56b689d51ce6f79df68bbd0bebd5`.
See `vendor/LICENSE-loader`. Font licensing is in `assets/FONT-LICENSE.txt`.
The source wrapper does not contain IVONA's engine source.

Display power and suspend behavior were referenced from ViBE (commit e73a2a4):
https://github.com/disp06/vibe-ps-vita-music-player
