# Building Stremio for Switch 2

This repository contains the patches, the port's own code and the scripts that build everything. The build downloads the projects that the patches apply to and Stremio's app.

## Build

You need Ubuntu 24.04 (x86-64) with root access, Docker, 20 GB of free disk space and these packages:

`apt install clang lld llvm autoconf automake libtool make git curl zip unzip xz-utils zstd patch squashfs-tools e2fsprogs binutils default-jdk-headless python3-cryptography python3-fonttools python3-numpy python3-pil libglib2.0-bin`

**Use a virtual machine or a spare computer.** The scripts start Docker and register QEMU as the system-wide handler for ARM64 programs.

Run `make` in the repository's folder. It makes the console program, `nx2-stremio.nro`, and the image, `nx2-stremio.img`, as a release has them: copy both to `/switch/nx2-stremio` on the SD card. After a change, run it again: it only builds what the change affects. If a step fails, `make` shows the end of its log and continues from there the next time. All logs are in `log/`.

The same commit always gives the same files, as long as Alpine and devkitPro have the same packages. They only keep the latest version of each, so `make` stops when one is not the version that was tested. To use the new versions, run `NEW_PACKAGES=1 make`, then the tests. If `artpatch.py` or `muslpatch.py` fails with them, build the old version from Alpine's `aports`, using the commit listed in `licences/README.md`.

## Folders

| Folder | Contents |
| --- | --- |
| `patches/` | Changes to chromium-nx (the Linux layer), the Android Translation Layer, art_standalone (Android's runtime) and FFmpeg |
| `src/` | The port's own programs, such as `start.c`, which downloads and launches Stremio |
| `image/` | Configuration files for the image. `app` sets the version of Stremio |
| `build/` | Build scripts |
| `test/`, `tools/` | Tests and debugging tools |
| `licences/` | Licences of every component in a build |

## Change something

`make` puts the projects in these folders, with the patches applied. Edit them there, and the next `make` writes your changes to `patches/`.

| Folder | Project |
| --- | --- |
| `gxsrc/` | chromium-nx |
| `atlsrc/` | Android Translation Layer |
| `art/rel/` | art_standalone |
| `ff/ffmpeg-9.1/` | FFmpeg |

**To move to a new version of Stremio,** put its URL, size and SHA-256 in `image/app` and its URL in `README.md`, then run `make`.

**To make a release,** set the version in `gxsrc/gx/version.h`, run `make`, commit, and run `make release`. Create a GitHub release tagged with the version, such as `v1.0.0`, and attach the zip and `source-code-for-developers.tar` as they are. Link the zip at the top of the notes. Stremio updates itself from the zip, so don't rename it or pack it again.

## Test

The tests run on a PC. Before the first one, run `apt install ffmpeg gcc pkg-config libavformat-dev libfreetype-dev` and `test/films.sh`. Run `make pc` before each test.

| Command | What it tests |
| --- | --- |
| `test/walks.sh WALK:25`, then `test/faults.sh WALK` | The whole app, using the button presses in `test/presses/WALK.txt`. It saves every 25th frame and lists any faults |
| `test/first-image.sh`, then `test/first-start.sh SECONDS` | The first start. `test/first-fail.sh` tests how it handles errors |
| `test/decoder/run.sh` | The video decoders |
| `test/update/test.py` | Updates, including a power cut at every step |
| `test/start/run.sh FONT.ttf` | The start screen |
| `test/drawing/cmp.sh` | Drawing code, compared with GTK |

Run these walks after any change: `pages14`, `search14`, `set9`, `osd43`, `scroll` and `leave`. To test the other players, put `FILM=none.mp4 NONE_FOR='mpv|VLC|vlc|Lavf'` in front of `test/walks.sh` and use the walk `errpick` for VLC or `errpick4` for MPV.

On the console, hold L while Stremio starts to open the debug menu.

## Contribute

In a pull request, describe the problem, the change and how you tested it. Read through a `log.txt` before you attach it, and never attach `stremio-data.ext4`, because it contains your login.

## Licence

GPL-2.0-or-later (`LICENSE`), except for:

- `patches/`: see `patches/README.md`
- `build/docker/console/install.sh` and `image/keymap.xkb`: MIT
- `src/hevc10/`: LGPL-2.1-or-later
- `test/drawing/recorder.patch`: GPL-3.0

Contributions are licensed under the same terms as the file they change.
