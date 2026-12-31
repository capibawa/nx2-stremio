# Licences

This page lists every component of a build and its licence. The full licence texts are in this folder.

The source of the port's own code, and of every component under the GPL, LGPL or MPL, is in the release's `source-code-for-developers.tar`.

Stremio's app isn't listed because it isn't part of a build. The console downloads it from Stremio.

## Modified or bundled components

| Part | Version | Licence |
| --- | --- | --- |
| The port's own code | | GPL-2.0-or-later |
| [chromium-nx](https://github.com/shodowlo/chromium-nx) | b76cc0a, changed | GPL-2.0 |
| [Linux Kernel Library](https://github.com/lkl/linux) | 276e63de2, changed by chromium-nx | GPL-2.0 with syscall note |
| [FFmpeg](https://ffmpeg.org) | 9.1, changed | LGPL-2.1-or-later |
| [Android Translation Layer](https://gitlab.com/android_translation_layer/android_translation_layer) | 2db8158, changed | GPL-3.0-or-later |
| [art_standalone](https://gitlab.com/android_translation_layer/art_standalone) | 381138f, changed | Apache-2.0; core library GPL-2.0 with Classpath exception; ICU, Bouncy Castle and fdlibm their own (`art_standalone.txt`); wolfssljni GPL-2.0-or-later |
| [bionic_translation](https://gitlab.com/android_translation_layer/bionic_translation) | 764bd6c, mostly rewritten | Apache-2.0; its loader BSD-2-Clause (`bionic_translation.txt`) |
| [wolfSSL](https://github.com/wolfSSL/wolfssl) | 5.9.6 | GPL-3.0-or-later |
| [libounce, OunceVK](https://github.com/ouncebrew) | 2026-12-24 | ISC, MIT |
| [dav1d](https://code.videolan.org/videolan/dav1d) | devkitPro's | BSD-2-Clause |
| [VIXL](https://github.com/Linaro/vixl) | 8.0.0 | BSD-3-Clause |
| [QR Code generator](https://www.nayuki.io/page/qr-code-generator-library) by Project Nayuki | | MIT |

`nx2-stremio.nro` also contains devkitPro's builds of FreeType, bzip2, libpng, zlib, curl and Mbed TLS. Their licences are in `console-program/`.

## Fonts

- Roboto, Copyright 2011 Google Inc.: Apache-2.0
- Noto, with smaller emoji, fewer symbols and no hinting: SIL Open Font License 1.1 (`fonts/noto.txt`)
- DejaVu Sans: Bitstream Vera (`fonts/dejavu.txt`)
- Jost, two weights with fewer letters, in the console program: SIL Open Font License 1.1 (`fonts/jost.txt`)

## Alpine Linux packages

These packages are as Alpine built them, with two exceptions: one function in musl is changed and its deliberate crashes call `abort`, and ICU includes fewer languages. Their licence texts are in `alpine/`, sorted by source package. The last column is the commit in Alpine's [aports](https://gitlab.alpinelinux.org/alpine/aports) that a package was built from.

@TABLE@
