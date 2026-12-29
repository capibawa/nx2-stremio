# tests: what the tests are made and run with
FROM debian:13
RUN dpkg --add-architecture arm64
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential gcc-aarch64-linux-gnu libc6-dev-arm64-cross qemu-user-static \
    flex bison bc pkg-config libelf-dev python3 git make rsync cpio ca-certificates file gdb-multiarch \
    mesa-vulkan-drivers mesa-vulkan-drivers:arm64 libvulkan1:arm64 libvulkan-dev vulkan-validationlayers \
    libavcodec-dev:arm64 libavutil-dev:arm64 libdav1d-dev:arm64 e2fsprogs strace \
    ffmpeg libavformat-dev libavcodec-dev libavutil-dev libfreetype-dev libpng-dev libbrotli-dev libbz2-dev libcurl4-openssl-dev zlib1g-dev \
    zip unzip curl iproute2 openssl squashfs-tools python3-cryptography python3-numpy python3-pil && update-ca-certificates && git config --system --add safe.directory '*'
