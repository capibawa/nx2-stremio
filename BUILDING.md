# Building Stremio for Switch 2

## Build

You need a Linux PC (x86-64) with git, make, 25 GB of free disk space, and Docker that runs without `sudo`.

1. Run `make` in the repository's folder.
2. Copy `nx2-stremio.nro` and `nx2-stremio.img` to `/switch/nx2-stremio` on the SD card.

After a change, run `make` again. It only builds what the change affects. If a step fails, `make` shows you the end of its log, and the next run continues from that step.

Everything else that the build makes goes to `out/`, with the logs in `out/log/`. To start over, delete the folder with `sudo rm -rf out`.

The build runs in containers, where the version of every tool and package is fixed, so the same commit always gives the same files. It does change one thing outside them: it registers QEMU as your PC's handler for ARM64 programs, until you restart.

## Folders

| Folder | Contents |
| --- | --- |
| `projects/` | Other people's projects, with our changes: chromium-nx (the Linux layer), the Android Translation Layer, art_standalone (Android's runtime), bionic_translation (the loader of Android's libraries) and FFmpeg |
| `src/` | The port's own programs, such as `start.c`, which downloads and launches Stremio |
| `image/` | The files of the image that are written by hand, in the folders they have there |
| `build/` | Build scripts and containers |
| `test/`, `tools/` | Tests and debugging tools |
| `licences/` | Licences of every component in a build |

## Test

`make test` runs all the tests. It takes about 10 minutes on a PC with at least four processors and 12 GB of free memory. With less than that, it runs them one by one, which takes longer and still needs 8 GB.

While you work on something, you can run only the tests you name. This takes half a minute:

```sh
make test only="log start update decoder"
```

| Test | What it tests |
| --- | --- |
| `walks` | The whole app, using the button presses in `test/presses/` |
| `vulkan` | One walk that plays a film, with the menus drawn with Vulkan as on the console |
| `first` | The first start, and how it handles errors |
| `screen` | What the console draws with Vulkan, compared with saved pictures |
| `decoder` | The video decoders |
| `hevc` | HEVC: the fast transforms and intra prediction against the plain C, then the official test streams against FFmpeg's checksums (81 MB, downloaded once) |
| `pace` | When each picture of a film is shown |
| `update` | Updates, including a power cut at every step |
| `start` | The start screen |
| `log` | That the log has no keys, links or titles |

The results are in `out/test/`, where each walk has a folder with its log, faults and pictures. Look at each walk's `sheet.png` yourself too, because a walk can pass even when a picture looks wrong.

To run a single walk, such as `pages14`:

```sh
bash build/in.sh tests 'bash test/walk.sh pages14'
```

To debug on the console, hold L while Stremio starts. This opens the debug menu.

## Update

### Stremio

1. Put the new version's URL, size and SHA-256 in `image/usr/share/stremio/app`.
2. Put the same URL in `README.md`, under "Troubleshooting". `make release` stops if the two differ.
3. Run `make`.

### Tools and packages

1. Edit `build/containers/NAME/Dockerfile` and build it with `docker build -t NAME build/containers/NAME`.
2. Put `NAME` in `build/containers/NAME/image`, so that the build uses your container. Then run `make` and `make test`.
3. Commit the `Dockerfile` and start the workflow "Containers" under Actions on GitHub, which publishes the container. Put the address it shows in the `image` file.

If `muslpatch.py` fails with a new package, build the old version from Alpine's `aports`. The commit to use is in `licences/README.md`.

## Release

1. Set the version in `projects/chromium-nx/gx/version.h`, run `make` and commit.
2. Run `make release`.
3. Create a GitHub release tagged with the version, such as `v1.0.0`, and attach the two files in `out/release/`. Don't rename the zip or pack it again, because Stremio updates itself from it.

## Contribute

In your pull request, describe the problem, what you changed and how you tested it. If you attach a `log.txt`, read through it first. Never attach `stremio-data.ext4`, because it contains your login.

Your contribution is licensed under the same terms as the file it changes.

## Licence

The port is GPL-2.0-or-later (`LICENSE`), except for:

- `projects/`: see `projects/README.md`
- `build/containers/console/install.sh` and `image/usr/share/gx/keymap.xkb`: MIT
- `src/hevc10/`: LGPL-2.1-or-later
