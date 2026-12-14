# Maxim Vita

**Read Russian books offline on PS Vita with the IVONA Maxim voice.** Open a UTF-8 TXT file and listen with the screen on or off. Speech is generated on the Vita. Once the voice is installed, you can leave Wi-Fi off.

**Maxim Vita — офлайн-читалка для PS Vita с русским голосом IVONA Максим.** Откройте книгу в формате TXT (UTF-8) и нажмите X, чтобы слушать её. Для чтения без озвучки выберите O при первом запуске. Настройки открываются кнопкой START.

You can also use Maxim Vita as a regular text reader without downloading the voice. Self-reading mode includes a full-screen view, four text sizes and automatic page turns.

[Download the latest VPK](https://github.com/disp06/max_idinahuy/releases/latest) · [Changelog](CHANGELOG.md) · [Report a problem](https://github.com/disp06/max_idinahuy/issues)

## Install or update

1. Use a homebrew-enabled PS Vita with [kubridge](https://github.com/TheOfficialFloW/kubridge) installed and active. Reboot after installing the plugin. It is separate from the VPK.
2. Install the reader VPK using VitaShell. To upgrade, install over the existing app. Keep your books, adjacent `.pos` bookmarks and `ux0:data/maxim/` folder.
3. Copy **UTF-8 TXT** books into `ux0:books/` or its subfolders. For a different location, open **START → Book folder**, press X to enter folders and Square to choose one. L/R switches between accessible ux0 and uma0 storage. Older books may be in `ux0:data/maxim/books/`.
4. The welcome screen appears once when you first use 0.2.4, including after an upgrade. Press **X** to use an existing Russian voice or download it over Wi-Fi. Press **O** for self-reading with no network request.

## Listen to a book

In **Read aloud** mode, press Square in the library to try a short Russian sample. Press X to open a book and X again to start listening. Allow time for the first voice load and audio buffering.

| Button | While listening |
| --- | --- |
| Triangle | Pause and save your place, even with the screen off |
| Select | Switch the display off or on while audio continues |
| START | Pause and open Settings |
| Left / Right | Move through the text while paused |
| O | Close the book while paused |

Bookmarks follow completed speech chunks. A short passage can repeat after resuming. Maxim is a Russian voice. Displaying another language does not install a voice for it.

## Read on your own

Press **START → Reading mode** to switch between **Self-reading** and **Read aloud**. Use Up/Down to select a setting and Left/Right to change it. START or O closes Settings.

| Button | Self-reading |
| --- | --- |
| Left / Right | Previous or next page |
| Up / Down | Increase or decrease text size |
| X | Toggle full-screen focus view |
| Square | Toggle timed page turns. Set 15, 30, 45, 60 or 90 seconds in Settings |
| Triangle | Save your place |
| O | Leave focus view or close the book |
| START | Adjust orientation, theme, accent, burn-in shift, folder, reading mode, size and timing |

## Voice installation and privacy

Open **START → Russian TTS → X** to download, check or repair the voice later. Allow **250 MiB free** for first setup. The current download is about 212 MiB. The engine and voice data are separate from the VPK and source. Use voice files you are licensed to use.

The installer fetches [manifest.json](http://79.164.215.46/max/maxim/manifest.json) and files from the configured server over plain HTTP. Use a trusted network. Downloads are checked against the manifest for size and SHA-256. The three engine libraries also have hashes built into the app. Other manifest entries rely on the server and connection. The app caches successful checks for unchanged files. It does not send book text to a speech service.

After a download, check **Reading mode** if you already had a book open. If installation fails, reconnect to Wi-Fi, check storage and retry from Russian TTS. For manual installation, the expected engine location is `ux0:data/maxim/voice/libttsivonavoice.so` alongside the rest of the voice package.

## Troubleshooting

- If no books appear, check the selected folder, TXT extension and UTF-8 encoding. A folder lists up to 128 entries.
- If speech stops, pause and copy `ux0:data/maxim/run.log` **before restarting**. The next launch resets it. Check for direct playback, audio errors and rebuffer counts. Direct playback can have gaps. Remove private titles or paths before sharing logs.
- Report the app version, steps, firmware, plugin setup and whether the Russian sample works. See [validation notes](VALIDATION.md).

## Build from source

Use VitaSDK with CMake and the packages kubridge, libvita2d, freetype, libpng, zlib, bzip2 and libjpeg-turbo. The packaged glyph atlas and font are included.

```sh
export VITASDK=/absolute/path/to/vitasdk
export PATH="$VITASDK/bin:$PATH"
cmake -S . -B build
cmake --build build -j4
```

The output is `build/MaximVita-0.2.4-reader.vpk` with title ID `MAXM00001` and Vita APP_VER `02.04`. The loader adapts ARM32 Android libraries through kubridge. The engine runs on a single synthesis worker, with a separate PCM playback thread when available. Speech requests a 444 MHz CPU clock and restores the previous lower frequency after playback. This may increase battery use.

## Credits

ELF loader adapted from Andy Nguyen / TheOfficialFloW's MIT-licensed
`gtasa_vita`, commit `96941714673c56b689d51ce6f79df68bbd0bebd5`.
See `vendor/LICENSE-loader`. Font licensing is in `assets/FONT-LICENSE.txt`.
The source wrapper does not contain IVONA's engine source.

Display power and suspend behavior were referenced from ViBE (commit e73a2a4):
https://github.com/disp06/vibe-ps-vita-music-player
