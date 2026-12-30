# Projects

The port is built on these five projects, which other people started. We maintain our own copies here, with changes to run Stremio on the Switch 2 and only the files that the port uses. All changes have been made since December 2026.

| Folder | From | Version | Licence |
| --- | --- | --- | --- |
| `chromium-nx` | [shodowlo/chromium-nx](https://github.com/shodowlo/chromium-nx) | b76cc0a | GPL-2.0, except for `gxhost.h` and `gxhost.c` (GPL-2.0-or-later) |
| `android_translation_layer` | [Android Translation Layer](https://gitlab.com/android_translation_layer/android_translation_layer) | 2db8158 | GPL-3.0, except for Project Nayuki's QR code generator (MIT) and the files from the Android Open Source Project (Apache-2.0) |
| `art_standalone` | [art_standalone](https://gitlab.com/android_translation_layer/art_standalone) | a1edfc40, with upstream's changes up to 381138f | Apache-2.0, except for `libcore/ojluni` (GPL-2.0 with Classpath exception), `external/wolfssljni` (GPL-2.0-or-later), and `external/bouncycastle`, `external/fdlibm` and `external/icu` (their own, in `NOTICE`) |
| `bionic_translation` | [bionic_translation](https://gitlab.com/android_translation_layer/bionic_translation) | 764bd6c | Apache-2.0, except for `linker/linker.c` (BSD-2-Clause) |
| `ffmpeg` | [FFmpeg](https://github.com/FFmpeg/FFmpeg) | 9.1 | LGPL-2.1-or-later |

## See what we changed

Each project was first added unchanged, in a commit called `chore: add NAME VERSION`. To see what has changed since, find that commit and run:

```sh
git diff --diff-filter=d COMMIT HEAD -- projects/NAME
```

This hides the files that were removed. To see those too, leave out `--diff-filter=d`.

`art_standalone` was added in three commits, because the rest of its runtime and Java's core library came later.

## bionic_translation

This project opens the app's own libraries, which are made for Android. Upstream's version works with any app, on four processors and two C libraries. Ours is mostly rewritten and only has what Stremio's libraries need. If a new version of the app needs more, `make` says so.

## art_standalone

We left out two of upstream's changes, cf07335 and db13386, which let the runtime make lambdas. We don't need them, because D8, which compiles Java's core library here, writes lambdas out as classes.
