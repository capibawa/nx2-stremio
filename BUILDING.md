# Building Stremio for Switch 2

You need a Linux PC (x86-64) with git, make, 25 GB of free disk space, and Docker that runs without `sudo`.

Run `make` in the repository's folder, then copy `nx2-stremio.nro` and `nx2-stremio.img` to `/switch/nx2-stremio` on the SD card. After a change, run it again: it only builds what the change affects. If a step fails, `make` shows the end of its log and continues from there the next time.

Everything else goes to `out/`, with the logs in `out/log/`. To start over, delete it with `sudo rm -rf out`.

The build runs in containers with fixed versions of all tools and packages, so the same commit always gives the same files. It also registers QEMU as the system-wide handler for ARM64 programs, until the next restart.

## Folders

| Folder | Contents |
| --- | --- |
| `projects/` | chromium-nx (the Linux layer), the Android Translation Layer, art_standalone (Android's runtime), bionic_translation (the loader of Android's libraries) and FFmpeg, with our changes |
| `src/` | The port's own programs, such as `start.c`, which downloads and launches Stremio |
| `image/` | The files of the image that are written by hand, in the folders they have there |
| `build/` | Build scripts and containers |
| `test/`, `tools/` | Tests and debugging tools |
| `licences/` | Licences of every component in a build |

## Test

`make test` takes about 10 minutes if the PC has at least four processors and 12 GB of free memory. With less, it runs the tests one by one, which takes longer and needs 8 GB. To run only some of the tests, name them: `make test only="log start update decoder"` takes half a minute.

| Test | What it tests |
| --- | --- |
| `walks` | The whole app, using the button presses in `test/presses/` |
| `vulkan` | The same with menus drawn with Vulkan, as on the console |
| `first` | The first start, and how it handles errors |
| `decoder` | The video decoders |
| `hevc` | HEVC against FFmpeg's checksums, with the official test streams (81 MB, downloaded once) |
| `pace` | When each picture of a film is shown |
| `update` | Updates, including a power cut at every step |
| `start` | The start screen |
| `log` | That the log has no keys, links or titles |

The results are in `out/test/`. Each walk leaves its log, faults and pictures there. Look at its `sheet.png` too, because the tests don't notice a wrong picture.

To run a single walk, such as `pages14`, use `bash build/in.sh tests 'bash test/walk.sh pages14'`.

On the console, hold L while Stremio starts to open the debug menu.

## Update

### Stremio

Put the new version's URL, size and SHA-256 in `image/usr/share/stremio/app` and its URL in `README.md`, then run `make`.

### Tools and packages

1. Edit `build/containers/NAME/Dockerfile` and build it with `docker build -t NAME build/containers/NAME`.
2. Put `NAME` in `build/containers/NAME/image`, then run `make` and `make test`.
3. Commit the `Dockerfile` and start the workflow "Containers" under Actions on GitHub. Put the address it shows in the `image` file.

If `muslpatch.py` fails with a new package, build the old version from Alpine's `aports`, using the commit in `licences/README.md`.

## Release

1. Set the version in `projects/chromium-nx/gx/version.h`, run `make` and commit.
2. Run `make release`.
3. Create a GitHub release tagged with the version, such as `v1.0.0`, and attach the two files in `out/release/`. Stremio updates itself from the zip, so don't rename it or pack it again.

## Contribute

In a pull request, describe the problem, the change and how you tested it. Read through a `log.txt` before you attach it, and never attach `stremio-data.ext4`, because it contains your login.

## Licence

GPL-2.0-or-later (`LICENSE`), except for:

- `projects/`: see `projects/README.md`
- `build/containers/console/install.sh` and `image/usr/share/gx/keymap.xkb`: MIT
- `src/hevc10/`: LGPL-2.1-or-later
- `test/drawing/recorder.patch`: GPL-3.0

Contributions are licensed under the same terms as the file they change.
