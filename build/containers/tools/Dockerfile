# tools: what all is made with but the console program. /arm64/image: Alpine's packages for the console; /arm64/dev: the same with what is needed to
# compile for them; /arm64/packages: those of which only a part is used
FROM alpine:edge
RUN echo https://dl-cdn.alpinelinux.org/alpine/edge/testing >> /etc/apk/repositories
RUN apk add --no-cache bash coreutils findutils grep sed gawk diffutils tar util-linux rsync file make git curl zip unzip xz zstd \
    clang lld llvm binutils meson glib-dev wayland-dev openjdk17-jdk apache-ant android-build-tools icu shaderc squashfs-tools e2fsprogs python3 py3-pip
RUN pip install --no-cache-dir --break-system-packages --only-binary :all: fonttools==4.69.1 pillow==13.0.0
RUN set -e; mkdir -p /arm64/image/etc/apk /arm64/packages; cp -r /etc/apk/repositories /etc/apk/keys /arm64/image/etc/apk/; cp /usr/share/apk/keys/aarch64/* /arm64/image/etc/apk/keys/; \
    arm64() { apk "$@" --no-cache --arch aarch64; }; \
    arm64 add --no-scripts --root /arm64/image --initdb android-translation-layer font-dejavu ca-certificates-bundle tzdata busybox; cp -a /arm64/image /arm64/dev; \
    arm64 add --no-scripts --root /arm64/dev art_standalone-dev musl-dev gcc libstdc++-dev zlib-static lz4-dev xz-dev icu-static openssl-dev openjdk17-jdk \
        gtk4.0-dev vulkan-loader-dev sqlite-dev libjpeg-turbo-dev libwebp-dev libandroidfw-dev; \
    arm64 fetch -q --keys-dir /arm64/image/etc/apk/keys -o /arm64/packages icu-data-full font-roboto font-noto-emoji $(printf 'font-noto-%s ' \
        naskh-arabic hebrew ethiopic thai devanagari gujarati gurmukhi tamil malayalam bengali telugu kannada oriya sinhala khmer lao myanmar tibetan symbols)
RUN git config --system --add safe.directory "*"
