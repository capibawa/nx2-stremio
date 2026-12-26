# Building Stremio for Switch 2

This repository contains the patches, the port's own code and the scripts that build everything. `setup.sh` downloads the projects that the patches apply to, and Stremio's app for testing on a PC.

## Build

You need Ubuntu 24.04 (x86-64) with root access, Docker, 25 GB of free disk space and these packages:

`apt install clang lld llvm autoconf automake libtool make git curl zip unzip zstd patch squashfs-tools e2fsprogs binutils default-jdk-headless python3-cryptography python3-fonttools python3-numpy python3-pil libglib2.0-bin`

**Use a virtual machine or a spare computer.** The scripts start Docker, register QEMU as the system-wide handler for ARM64 programs and mount system folders inside the work folder.

```
bash setup.sh
bash /tmp/w/build/all.sh
```

`setup.sh` creates the work folder `/tmp/w`, where the whole build takes place. If `all.sh` fails, run it again and it resumes at the step that failed. The logs are in `/tmp/w/first/`.

- **`/tmp` is cleared when the machine restarts.** Save your changes with `build/source.sh FOLDER` before then.
- Before you delete `/tmp/w`, unmount everything that `grep /tmp/w /proc/mounts` lists.
- Alpine only keeps the latest version of each package. If `artpatch.py` or `muslpatch.py` fails because a package has changed, build the old version from Alpine's `aports`, using the commit listed in `licences/README.md`.

## Folders

| Folder | Contents |
| --- | --- |
| `patches/` | Changes to chromium-nx (the Linux layer), the Android Translation Layer, art_standalone (Android's runtime) and FFmpeg |
| `src/` | The port's own programs, such as `start.c`, which downloads and launches Stremio |
| `image/` | Configuration files for the image. `app` sets the version of Stremio |
| `build/` | Build scripts |
| `test/`, `tools/` | Tests and debugging tools |
| `licences/` | Licences of every component in a build |

## Rebuild after a change

Run these commands in `/tmp/w`.

| What you changed | What to run |
| --- | --- |
| Java in `atlsrc` | `build/java.sh`, `build/compile.sh layer app`, `build/image.sh` |
| C in `atlsrc` | `python3 build/layer.py`, `build/image.sh` |
| `gxsrc` | `build/pc.sh` for the PC, `build/console.sh` for the console |
| `src/start.c` | `build/start.sh`, `build/image.sh` |
| `src/artcore.cc`, C++ in `art/rel` | `build/dex2oat.sh dex2oat hook`, `cp art/out/dex2oat a64/aot/tmp/d2o`, `build/compile.sh core layer app`, `build/image.sh` |
| `external/wolfssljni` in `art/rel` | `build/wolfssl-java.sh`, `build/image.sh` |
| Alpine's packages | `build/icu.sh`, `python3 build/release/texts.py a64/atldev/lib/apk/db/installed a64/astage licences/alpine` |

**To move to a new version of Stremio,** put its URL, size and SHA-256 in `image/app` and save the APK as `apk/tv.apk`. If it adds languages, run `build/icu.sh`. Then delete `pretend.done`, `java.done` and `image.done` from `first/` and run `build/all.sh`.

**To commit your changes,** run `build/source.sh FOLDER`, which copies them to your clone of the repository in FOLDER. New files have to be added with `git -C /tmp/w add FILE` first.

**To make a release,** set the version in `gxsrc/gx/version.h`, then run `build/console.sh`, `build/image.sh` and `build/release.sh`. Create a GitHub release tagged with the version, such as `v1.0.0`, and attach the zip and `source-code-for-developers.tar` as they are. Link the zip at the top of the notes. Stremio updates itself from the zip, so don't rename it or pack it again.

## Test

The tests run on a PC. Before the first one, run `apt install ffmpeg pkg-config libavformat-dev libfreetype-dev` and `test/films.sh`.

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
