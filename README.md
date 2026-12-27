# Stremio for Switch 2

The official Stremio app for Android TV, running natively on a Switch 2 with kaiHEN. This is an unofficial port, not made or supported by Stremio.

**[Download the latest version](https://github.com/capibawa/nx2-stremio/releases/latest)**

The app's ARM64 code runs directly on the CPU, without emulation. The [Android Translation Layer](https://gitlab.com/android_translation_layer/android_translation_layer) provides the parts of Android it needs, and [chromium-nx](https://github.com/shodowlo/chromium-nx) provides the Linux underneath.

<img src="screenshots/home.jpg" alt="Home page">

<img src="screenshots/film.jpg" alt="A film's page" width="49%"> <img src="screenshots/player.jpg" alt="Player" width="49%">

Films shown: Big Buck Bunny, Sintel and others by the Blender Foundation, CC BY.

## Features

- Hardware decoding for H.264, VP9 and AV1 video up to 4K, the last two also in 10-bit
- HEVC and 10-bit H.264 video: software decoding with NEON, up to 4K at 24 fps. High-bitrate remuxes may drop frames.
- 4K output when docked, and 1080p in handheld mode
- HDR output for HDR films
- VRR frame pacing in handheld mode, up to 120 Hz
- 5.1 surround sound when the console's TV sound is set to surround

## Planned

- Hardware decoding for HEVC, if homebrew can access it
- In-app trailers

## Install

1. Download `nx2-stremio-<version>.zip` from the [latest release](https://github.com/capibawa/nx2-stremio/releases/latest) and copy its `switch` folder to the root of your SD card. You need 400 MB of free space.
2. Hold R while launching a Switch 2 game to open the homebrew menu, then start Stremio.
3. The first launch downloads Stremio (75 MB) and sets it up.
4. Sign in with your phone or computer, using the QR code or the link on the screen.

## Buttons

| Button | Action |
| --- | --- |
| D-pad, left stick | Move |
| A | Select; hold on a poster for more options |
| B | Back |
| X | Play or pause |
| L, ZL / R, ZR | Rewind / fast-forward |
| + | Close Stremio; play or pause during a film |

The touch screen works too.

## Players

You can change the player in Stremio's settings or during playback.

- Default (ExoPlayer) is the best choice for most films.
- VLC handles styled subtitles (SSA/ASS) best.
- MPV: fallback for files the others can't play

Trailers and web links show a QR code that you can open on your phone.

## Updates

When a new version is available, Stremio offers it at startup. Press A to install it. If the new version doesn't start, open it once more and you can go back to the old one.

You can also update by hand: copy the `switch` folder from the new download over the old one. This also repairs an update that was interrupted. Either way, you stay signed in.

## Troubleshooting

- Logs are saved to `/switch/nx2-stremio/log.txt` and overwritten on each launch. Copy the file before you start Stremio again. It names the servers that Stremio connected to, but leaves out keys, links and titles.
- If the download keeps failing, get [the app](https://dl.strem.io/android/v1.14.1-androidTV/com.stremio.one-1.14.1-104545729-arm64-v8a.apk) on another device and save it as `/switch/nx2-stremio/stremio.apk`.

## Sharing

- **Never share a `stremio-data.ext4` that you have used.** It contains your login and your add-ons' keys.
- If you redistribute this download, the GPL requires you to offer the release's `source-code-for-developers.tar` alongside it. `licences/README.md` lists every component and its licence.

To build the port yourself or contribute, see [BUILDING.md](https://github.com/capibawa/nx2-stremio/blob/main/BUILDING.md).
