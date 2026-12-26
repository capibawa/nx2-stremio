# tests: what the tests are made and run with
FROM debian:13
RUN dpkg --add-architecture arm64
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential gcc-aarch64-linux-gnu libc6-dev-arm64-cross qemu-user-static \
    flex bison bc pkg-config libelf-dev python3 git make rsync cpio ca-certificates file gdb-multiarch \
    libegl1:arm64 libgles2:arm64 libegl-mesa0:arm64 libgl1-mesa-dri:arm64 libegl-dev:arm64 libgles-dev:arm64 \
    libavcodec-dev:arm64 libavutil-dev:arm64 libdav1d-dev:arm64 e2fsprogs strace \
    ffmpeg libavformat-dev libavcodec-dev libavutil-dev libfreetype-dev libpng-dev libbrotli-dev libbz2-dev libcurl4-openssl-dev zlib1g-dev \
    zip unzip curl iproute2 openssl squashfs-tools python3-cryptography python3-numpy python3-pil && update-ca-certificates && git config --system --add safe.directory '*'
