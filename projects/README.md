# Projects

These projects come from others and are maintained here, with changes to run Stremio on the Switch 2 and only the files that the port uses. All changes have been made since December 2026.

| Folder | From | Version | Licence |
| --- | --- | --- | --- |
| `chromium-nx` | [shodowlo/chromium-nx](https://github.com/shodowlo/chromium-nx) | b76cc0a | GPL-2.0, except for `gxhost.h` and `gxhost.c` (GPL-2.0-or-later) |
| `android_translation_layer` | [Android Translation Layer](https://gitlab.com/android_translation_layer/android_translation_layer) | 2db8158 | GPL-3.0, except for Project Nayuki's QR code generator (MIT) and the files from the Android Open Source Project (Apache-2.0) |
| `art_standalone` | [art_standalone](https://gitlab.com/android_translation_layer/art_standalone) | a1edfc40, with upstream's changes up to 381138f | Apache-2.0, except for `libcore/ojluni` (GPL-2.0 with Classpath exception), `external/wolfssljni` (GPL-2.0-or-later), and `external/bouncycastle`, `external/fdlibm` and `external/icu` (their own, in `NOTICE`) |
| `bionic_translation` | [bionic_translation](https://gitlab.com/android_translation_layer/bionic_translation) | 764bd6c | Apache-2.0, except for `linker/linker.c` (BSD-2-Clause) |
| `ffmpeg` | [FFmpeg](https://github.com/FFmpeg/FFmpeg) | 9.1 | LGPL-2.1-or-later |

Each project was added unchanged first, in the commit `chore: add NAME VERSION` (art_standalone in three: the rest of its runtime and Java's core library came later). To see the changes since, run `git diff --diff-filter=d COMMIT HEAD -- projects/NAME` with that commit. Without `--diff-filter=d`, it also shows the files that were removed.

`bionic_translation` opens the app's own libraries, which are made for Android. It is mostly rewritten: upstream's works with any app, on four processors and two C libraries, and this one only has what Stremio's libraries need. `make` says so if a new version of the app needs more.

Two of upstream's changes to `art_standalone` are left out: they let the runtime make lambdas (cf07335, db13386). Here the compiler of Java's core library, D8, writes them out as classes.
