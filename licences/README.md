# Licences

These are the components of a build and their licences. The full licence texts are in this folder. The release's `source-code-for-developers.tar` contains the source of the port's own code and of every component under the GPL, LGPL or MPL. Stremio's app is not part of a build: the console downloads it from Stremio.

## Modified or bundled components

| Part | Version | Licence |
| --- | --- | --- |
| The port's own code | | GPL-2.0-or-later |
| [chromium-nx](https://github.com/shodowlo/chromium-nx) | b76cc0a, changed | GPL-2.0 |
| [Linux Kernel Library](https://github.com/lkl/linux) | 276e63de2, changed by chromium-nx | GPL-2.0 with syscall note |
| [FFmpeg](https://ffmpeg.org) | 9.1, changed | LGPL-2.1-or-later |
| [Android Translation Layer](https://gitlab.com/android_translation_layer/android_translation_layer) | 2db8158, changed | GPL-3.0-or-later |
| [art_standalone](https://gitlab.com/android_translation_layer/art_standalone) | a1edfc40, changed | Apache-2.0; core library GPL-2.0 with Classpath exception; wolfssljni GPL-2.0-or-later |
| [wolfSSL](https://github.com/wolfSSL/wolfssl) | 5.9.6 | GPL-3.0-or-later |
| [libounce, OunceVK](https://github.com/ouncebrew) | 2026-12-24 | ISC, MIT |
| [dav1d](https://code.videolan.org/videolan/dav1d) | devkitPro's | BSD-2-Clause |
| [VIXL](https://github.com/Linaro/vixl) | 8.0.0 | BSD-3-Clause |
| [QR Code generator](https://www.nayuki.io/page/qr-code-generator-library) by Project Nayuki | | MIT |

`nx2-stremio.nro` also contains devkitPro's builds of FreeType, bzip2, libpng, libjpeg-turbo, zlib, curl and Mbed TLS. Their licences are in `console-program/`.

## Fonts

- Roboto, Copyright 2011 Google Inc.: Apache-2.0
- Noto, with smaller emoji, fewer symbols and no hinting: SIL Open Font License 1.1 (`fonts/noto.txt`)
- DejaVu Sans: Bitstream Vera (`fonts/dejavu.txt`)
- Jost, two weights with fewer letters, in the console program: SIL Open Font License 1.1 (`fonts/jost.txt`)

## Alpine Linux packages

These packages are unmodified, except for one function in musl, three functions and two Java classes in art_standalone, and ICU, which includes fewer languages. Their licence texts are in `alpine/`, sorted by source package. The last column is the commit in Alpine's [aports](https://gitlab.alpinelinux.org/alpine/aports).

| Package | Version | Licence | Commit |
| --- | --- | --- | --- |
| android-translation-layer | 0_git20261019-r1 | GPL-3.0-only | 576456517b3b |
| art_standalone | 0_git20261018-r0 | Apache-2.0 | f35539597b0e |
| bionic_translation | 0_git20260927-r0 | Apache-2.0 | a2f284d4c6e3 |
| ca-certificates-bundle | 20261020-r0 | MPL-2.0 AND MIT | 1c5642bff0a8 |
| cairo | 1.18.4-r1 | LGPL-2.1-or-later OR MPL-1.1 | e54632f6ef65 |
| cairo-gobject | 1.18.4-r1 | LGPL-2.1-or-later OR MPL-1.1 | e54632f6ef65 |
| font-dejavu | 2.37-r6 | Bitstream-Vera | 59420f440b2e |
| fontconfig | 2.18.4-r0 | MIT | 44b9d3248e6c |
| freetype | 2.14.3-r0 | FTL OR GPL-2.0-or-later | ad16b0afc1a3 |
| fribidi | 1.0.18-r1 | LGPL-2.1-or-later | 75c62e8e6405 |
| gdk-pixbuf | 2.44.8-r0 | LGPL-2.1-or-later | 2fdebdd2a35d |
| glib | 2.90.2-r0 | LGPL-2.1-or-later | fa4232ca1f91 |
| graphene | 1.10.8-r6 | MIT | 8580eba3509b |
| gsettings-desktop-schemas | 51.0-r0 | LGPL-2.0-or-later | 4898e84a5637 |
| gtk4.0 | 4.24.2-r0 | LGPL-2.1-or-later | b78399424e8d |
| harfbuzz | 15.1.0-r0 | MIT | ca4d25288897 |
| icu-data-en | 78.3-r0 | ICU | 272562d96b1c |
| icu-libs | 78.3-r0 | ICU | 272562d96b1c |
| libandroidfw | 0_git20261018-r0 | Apache-2.0 | f35539597b0e |
| libatomic | 16.2.0-r2 | GPL-2.0-or-later AND LGPL-2.1-or-later | 7d42a70b0b61 |
| libblkid | 2.42.4-r6 | LGPL-2.1-or-later | 386e11548a08 |
| libbsd | 0.12.2-r0 | BSD-3-Clause | 02365e78d654 |
| libeconf | 0.8.8-r0 | MIT | 5eca3b0c3aff |
| libepoxy | 1.5.10-r1 | MIT | 84a227baf001 |
| libexpat | 2.11.0-r0 | MIT | 17a850105cb6 |
| libffi | 3.8.3-r0 | MIT | 86f26638c2b5 |
| libgcc | 16.2.0-r2 | GPL-2.0-or-later AND LGPL-2.1-or-later | 7d42a70b0b61 |
| libintl | 1.0-r1 | LGPL-2.1-or-later | 62a943aefa7e |
| libjpeg-turbo | 3.1.3-r0 | BSD-3-Clause AND IJG AND Zlib | 5fe6bebf850f |
| libmd | 1.3.0-r1 | BSD-3-Clause AND BSD-2-Clause AND ISC AND Beerware AND LicenseRef-Public-Domain | 9b11603581de |
| libmount | 2.42.4-r6 | LGPL-2.1-or-later | 386e11548a08 |
| libpng | 1.6.59-r0 | Libpng | a25817f50800 |
| libsharpyuv | 1.6.0-r0 | BSD-3-Clause | af8b48fabd19 |
| libstdc++ | 16.2.0-r2 | GPL-2.0-or-later AND LGPL-2.1-or-later | 7d42a70b0b61 |
| libucontext | 1.5.2-r0 | ISC | 91e8cfebbfc0 |
| libunwind | 1.8.3-r0 | MIT | 1789f1e1e73c |
| libwebp | 1.6.0-r0 | BSD-3-Clause | af8b48fabd19 |
| libxkbcommon | 1.13.2-r1 | MIT AND MIT-open-group AND HPND AND HPND-sell-variant AND LicenseRef-digital-equipment-corporation | 62a943aefa7e |
| lz4-libs | 1.10.0-r1 | BSD-2-Clause AND GPL-2.0-or-later | 1f16962f3423 |
| musl | 1.2.6-r7 | MIT | 68e3a21a1aa6 |
| pango | 1.58.2-r0 | LGPL-2.1-or-later | cffccd8e4645 |
| pcre2 | 10.49-r0 | BSD-3-Clause | da48785f59e5 |
| pixman | 0.46.4-r0 | MIT | 9337ac809a43 |
| sqlite-libs | 3.55.0-r0 | blessing | 2a17a7ad24d8 |
| tzdata | 2026f-r0 | Public-Domain | 99b2eee03e73 |
| wayland-libs-client | 1.26.0-r1 | MIT | 62a943aefa7e |
| wayland-libs-egl | 1.26.0-r1 | MIT | 62a943aefa7e |
| xkeyboard-config | 2.49-r0 | MIT | b42417bc5452 |
| zlib | 1.4-r0 | Zlib | b2950bb0ed4b |
