# Building Stremio for Switch 2

This repository contains the patches, the port's own code and the scripts that build everything. The build downloads the projects that the patches apply to and Stremio's app.

## Build

You need a Linux PC (x86-64) with Docker, git, make and 25 GB of free disk space. Your user has to be able to use Docker.

Run `make` in the repository's folder. It makes the console program, `nx2-stremio.nro`, and the image, `nx2-stremio.img`, as a release has them: copy both to `/switch/nx2-stremio` on the SD card. After a change, run it again: it only builds what the change affects. If a step fails, `make` shows the end of its log and continues from there the next time.

All other files are in `out/`, with a log of each step in `out/log/`. To build everything again, delete the folder with `sudo rm -rf out`: its files belong to root.

The steps run in three containers, which have all tools and packages in the versions that were tested, so the same commit always gives the same files. `make` also registers QEMU as the system-wide handler for ARM64 programs, until the next restart.

## Folders

| Folder | Contents |
| --- | --- |
| `patches/` | Changes to chromium-nx (the Linux layer), the Android Translation Layer, art_standalone (Android's runtime) and FFmpeg |
| `src/` | The port's own programs, such as `start.c`, which downloads and launches Stremio |
| `image/` | Configuration files for the image. `app` sets the version of Stremio |
| `build/` | Build scripts. `containers/` has the containers |
| `test/`, `tools/` | Tests and debugging tools |
| `licences/` | Licences of every component in a build |

## Change something

`make` puts the projects in these folders, with the patches applied. Edit them there, and the next `make` writes your changes to `patches/`.

| Folder | Project |
| --- | --- |
| `projects/chromium-nx/` | chromium-nx |
| `projects/android_translation_layer/` | Android Translation Layer |
| `projects/art_standalone/` | art_standalone |
| `projects/ffmpeg/` | FFmpeg |

**To move to a new version of Stremio,** put its URL, size and SHA-256 in `image/app` and its URL in `README.md`, then run `make`.

**To update the tools and packages,** or add one, edit `build/containers/NAME/Dockerfile`, build it with `docker build -t NAME build/containers/NAME`, and put `NAME` in `build/containers/NAME/image`. Then run `make` and the tests. When all is well, commit the `Dockerfile`, start the workflow "Containers" under Actions on GitHub, and put the address that it shows in the `image` file. If `artpatch.py` or `muslpatch.py` fails with a new version, build the old one from Alpine's `aports`, using the commit listed in `licences/README.md`.

**To make a release,** set the version in `projects/chromium-nx/gx/version.h`, run `make`, commit, and run `make release`. Create a GitHub release tagged with the version, such as `v1.0.0`, and attach the two files in `out/release/` as they are. Link the zip at the top of the notes. Stremio updates itself from the zip, so don't rename it or pack it again.

## Test

Run `make test` after any change. It takes about 15 minutes and needs 8 GB of free memory. To run some of the tests only, name them: `make test only="walks first"`.

| Test | What it tests |
| --- | --- |
| `walks` | The whole app, using the button presses in `test/presses/` |
| `first` | The first start, and how it handles errors |
| `decoder` | The video decoders |
| `hevc` | HEVC pictures against FFmpeg's checksums, with the official test streams (81 MB, downloaded once) |
| `pace` | When each picture of a film is shown |
| `update` | Updates, including a power cut at every step |
| `start` | The start screen |
| `log` | That the log has no keys, links and titles |

The results are in `out/test/`. Each walk has a folder with its log, its faults and its pictures: look at `sheet.png`, because a wrong picture isn't a fault.

To run a single walk, name its file in `test/presses/`: `bash build/in.sh tests 'bash test/walk.sh pages14'`. For the other players, add settings: `bash build/in.sh tests 'FILM=none.mp4 NONE_FOR="mpv|VLC|vlc|Lavf" bash test/walk.sh errpick'` uses VLC, and the walk `errpick4` MPV.

On the console, hold L while Stremio starts to open the debug menu.

## Contribute

In a pull request, describe the problem, the change and how you tested it. Read through a `log.txt` before you attach it, and never attach `stremio-data.ext4`, because it contains your login.

## Licence

GPL-2.0-or-later (`LICENSE`), except for:

- `patches/`: see `patches/README.md`
- `build/containers/console/install.sh` and `image/keymap.xkb`: MIT
- `src/hevc10/`: LGPL-2.1-or-later
- `test/drawing/recorder.patch`: GPL-3.0

Contributions are licensed under the same terms as the file they change.
