# Stremio for Switch 2

The official Stremio app for Android TV, running natively on a Switch 2 with kaiHEN. This is an unofficial port, not made or supported by Stremio.

**[Download the latest version](https://github.com/capibawa/nx2-stremio/releases/latest)**

<img src="screenshots/home.jpg" alt="Home page">

<img src="screenshots/film.jpg" alt="A film's page" width="49%"> <img src="screenshots/player.jpg" alt="Player" width="49%">

Films shown: Big Buck Bunny, Sintel and others by the Blender Foundation, CC BY.

## Features

- Hardware decoding for H.264, AV1 and VP9 up to 4K
- HDR output
- Up to 4K when docked, matching your TV, and 1080p in handheld mode
- VRR frame pacing in handheld mode, up to 120 Hz
- 5.1 surround sound
- Built-in updates

## Install

1. Download `nx2-stremio-<version>.zip` from the [latest release](https://github.com/capibawa/nx2-stremio/releases/latest) and copy its `switch` folder to the root of your SD card. You need 500 MB of free space.
2. Hold R while launching a Switch 2 game to open the homebrew menu, then start Stremio. The first launch downloads the app (75 MB).
3. Sign in with your phone or computer, using the QR code or the link on the screen.

The default language is English. You can change it in Stremio's settings.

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

## Playback

- H.264, AV1 and VP9 are decoded in hardware up to 4K, including 10-bit AV1 and VP9. VP8 is limited to 1080p.
- HEVC (H.265), 10-bit H.264 and older formats like DivX are decoded on the CPU. HEVC plays in 4K at 24 fps, but high-bitrate remuxes may drop frames.
- HDR10 and HLG films play in HDR if your screen supports it. Dolby Vision films play as HDR10.
- For 5.1, set the TV sound to surround in the console's settings. Dolby and DTS are decoded on the console, so passthrough isn't possible.
- Trailers and web links show a QR code to scan with your phone.

You can change the player in Stremio's settings or during playback. The default one (ExoPlayer) is the best choice for most films, and the only one with the right colours for Dolby Vision profile 5. VLC handles styled subtitles (SSA/ASS) best: the default player draws lines on top of each other when two people talk at once, and signs as text. MPV is a fallback for files the others can't play.

## Updates

Stremio checks for a new version while it's open and offers it the next time you start it. Press A to install it. If the new version doesn't start, open Stremio again and it will offer to go back to the old one.

To update by hand, copy the `switch` folder from the new download over the old one. This also fixes an interrupted update. You stay signed in either way.

## Troubleshooting

- If a 4K film stutters, it's probably HEVC. Try a smaller file, or one in H.264 or AV1.
- If the first download keeps failing, get [the app](https://dl.strem.io/android/v1.14.1-androidTV/com.stremio.one-1.14.1-104545729-arm64-v8a.apk) on another device and save it as `/switch/nx2-stremio/stremio.apk`.
- The log is `/switch/nx2-stremio/log.txt`. The log of the launch before that is next to it, `log-before.txt`. They include server names, but no keys, links or titles.

## Planned

- Hardware decoding for HEVC, if homebrew can access it
- In-app trailers

## How it works

The app's ARM64 code runs directly on the CPU, without emulation. The [Android Translation Layer](https://gitlab.com/android_translation_layer/android_translation_layer) provides the parts of Android it needs, and [chromium-nx](https://github.com/shodowlo/chromium-nx) provides the Linux layer underneath. The app itself isn't modified, and is only updated with new versions of this port.

To build the port yourself or contribute, see [BUILDING.md](https://github.com/capibawa/nx2-stremio/blob/main/BUILDING.md).

## Sharing

- **Never share a `stremio-data.ext4` that you have used.** It contains your login and your add-ons' keys.
- If you redistribute this download, the GPL requires you to offer the release's `source-code-for-developers.tar` alongside it. `licences/README.md` lists every component and its licence.
