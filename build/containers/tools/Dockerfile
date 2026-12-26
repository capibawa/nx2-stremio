# tools: what all is made with but the console program. /arm64/image: Alpine's packages for the console; /arm64/dev: the same with what is needed to
# compile for them; /arm64/packages: those of which only a part is used
FROM alpine:edge
RUN echo https://dl-cdn.alpinelinux.org/alpine/edge/testing >> /etc/apk/repositories
RUN apk add --no-cache bash coreutils findutils grep sed gawk diffutils tar util-linux rsync file make autoconf automake libtool patch git curl zip unzip xz zstd \
    clang lld llvm binutils meson glib-dev wayland-dev openjdk17-jdk java-common apache-ant android-build-tools icu squashfs-tools e2fsprogs python3 py3-pip
RUN pip install --no-cache-dir --break-system-packages --only-binary :all: fonttools==4.69.1 pillow==13.0.0
RUN set -e; mkdir -p /arm64/image/etc/apk /arm64/packages; cp -r /etc/apk/repositories /etc/apk/keys /arm64/image/etc/apk/; cp /usr/share/apk/keys/aarch64/* /arm64/image/etc/apk/keys/; \
    arm64() { apk "$@" --no-cache --arch aarch64; }; \
    arm64 add --no-scripts --root /arm64/image --initdb android-translation-layer font-dejavu ca-certificates-bundle tzdata busybox; cp -a /arm64/image /arm64/dev; \
    arm64 add --no-scripts --root /arm64/dev art_standalone-dev bionic_translation-dev musl-dev gcc libstdc++-dev zlib-static lz4-dev xz-dev icu-static openjdk17-jdk \
        gtk4.0-dev gtk4-layer-shell-dev mesa-dev mesa-gl vulkan-loader-dev openxr-dev wayland-protocols libgudev-dev libportal-dev libsecret-dev alsa-lib-dev \
        ffmpeg-dev sqlite-dev libwebp-dev libandroidfw-dev; \
    arm64 fetch -q --keys-dir /arm64/image/etc/apk/keys -o /arm64/packages icu-data-full font-roboto font-noto-emoji $(printf 'font-noto-%s ' \
        naskh-arabic hebrew ethiopic thai devanagari gujarati gurmukhi tamil malayalam bengali telugu kannada oriya sinhala khmer lao myanmar tibetan symbols)
# meson.build and dx look for Android's Java libraries here
RUN git config --system --add safe.directory "*"; mkdir -p /usr/lib/java; ln -s /arm64/dev/usr/lib/java/*.jar /usr/lib/java/; ln -s /arm64/dev/usr/bin/dx /usr/bin/dx
