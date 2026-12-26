# atl-build: compiles the layer's Java
FROM alpine:edge
RUN echo https://dl-cdn.alpinelinux.org/alpine/edge/testing >> /etc/apk/repositories
RUN apk add bash clang lld gcc g++ musl-dev binutils meson openjdk17-jdk java-common apache-ant android-build-tools \
    gtk4.0-dev alsa-lib-dev ffmpeg-dev libportal-dev art_standalone-dev bionic_translation-dev webkit2gtk-6.0-dev openxr-dev \
    vulkan-loader-dev sqlite-dev wayland-protocols libdrm-dev libgudev-dev gtk4-layer-shell-dev speech-dispatcher-dev \
    libsecret-dev libandroidfw-dev libwebp-dev
