# Stremio for Switch 2

This is the official Stremio app for Android TV, running natively on a Switch 2 with kaiHEN. The port is unofficial: Stremio didn't make it and doesn't support it.

**[Download the latest version](https://github.com/capibawa/nx2-stremio/releases/latest)**

<img src="screenshots/home.jpg" alt="Home page">

<img src="screenshots/film.jpg" alt="A film's page" width="49%"> <img src="screenshots/player.jpg" alt="Player" width="49%">

Films shown: Big Buck Bunny, Sintel and others by the Blender Foundation, CC BY.

## Features

- Hardware decoding for H.264, AV1 and VP9, up to 4K
- HDR output
- Up to 4K when docked, to match your TV, and 1080p in handheld mode
- VRR frame pacing in handheld mode, up to 120 Hz
- 5.1 surround sound
- Built-in updates

## Install

1. Make sure your SD card has 500 MB of free space.
2. Download `nx2-stremio-<version>.zip` from the [latest release](https://github.com/capibawa/nx2-stremio/releases/latest) and copy the `switch` folder inside it to the root of the card.
3. Hold R while you launch a Switch 2 game. This opens the homebrew menu, where you can start Stremio. The first time, it downloads the Stremio app itself (75 MB), so the console needs to be online.
4. Sign in on your phone or computer, with the QR code or the link on the screen.

Stremio starts in English. You can pick another language in its settings.

## Buttons

| Button | Action |
| --- | --- |
| D-pad, left stick | Move |
| A | Select; hold on a poster for more options |
| B | Back |
| X | Play or pause |
| L, ZL / R, ZR | Rewind / fast-forward |
| + | Close Stremio; during a film, play or pause |

You can also use the touch screen.

## Playback

The console decodes H.264, AV1 and VP9 in hardware up to 4K, including 10-bit AV1 and VP9. It does the same for VP8, but only up to 1080p.

HEVC (H.265), 10-bit H.264 and older formats like DivX have to be decoded on the CPU. HEVC still plays in 4K at 24 fps, even as a high-bitrate remux, but 4K at 50 or 60 fps may drop frames.

HDR10 and HLG films play in HDR if your screen supports it. Dolby Vision films play as HDR10.

To get 5.1, set the TV sound to surround in the console's settings. Dolby and DTS are decoded on the console, so passthrough to a receiver isn't possible.

Trailers and web links don't open on the console. You get a QR code to scan with your phone instead.

### Choosing a player

Stremio comes with three players. You can switch between them in its settings or while a film is playing.

The default is ExoPlayer, and it's the best choice for most films. It's also the only one that gets the colours right in Dolby Vision profile 5.

If a film has styled subtitles (SSA/ASS), use VLC, which handles them best. ExoPlayer shows signs as text, unless you turn on *Experimental ASS subtitles support* in Stremio's settings (Playback, at the bottom), and when two people talk at once it draws their lines on top of each other either way.

MPV is a fallback for files that the other two can't play.

## Updates

Stremio looks for a new version while it's open, and offers it the next time you start it. Press A to install it. If the new version doesn't start, open Stremio again and it will offer to go back to the old one.

You can also update by hand: download the new version and copy its `switch` folder over the old one. Do this too if an update was interrupted. You stay signed in either way.

## Troubleshooting

- If a 4K film stutters, it's probably HEVC at 50 or 60 fps, or your connection is too slow for it. Try a smaller file, or one in H.264 or AV1.
- If the first download keeps failing, get [the app](https://dl.strem.io/android/v1.14.1-androidTV/com.stremio.one-1.14.1-104545729-arm64-v8a.apk) on another device and save it on the SD card as `/switch/nx2-stremio/stremio.apk`.
- The log is `/switch/nx2-stremio/log.txt`, and `log-before.txt` next to it is from the launch before. Both include server names, but no keys, links or titles.

## Planned

- Hardware decoding for HEVC, if homebrew can access it
- Trailers inside the app

## How it works

The app's code is made for ARM64 processors like the one in the Switch 2, so it runs directly on the CPU, without emulation. The [Android Translation Layer](https://gitlab.com/android_translation_layer/android_translation_layer) provides the parts of Android that Stremio needs, and [chromium-nx](https://github.com/shodowlo/chromium-nx) provides the Linux layer underneath.

The app itself isn't modified. A newer Stremio only arrives with a new version of this port.

If you want to build the port yourself or contribute to it, start with [BUILDING.md](https://github.com/capibawa/nx2-stremio/blob/main/BUILDING.md).

## Sharing

- **Never share a `stremio-data.ext4` that you have used.** It contains your login and your add-ons' keys.
- If you pass this download on to others, the GPL requires you to offer the release's `source-code-for-developers.tar` alongside it. Every component and its licence is listed in `licences/README.md`.
