# cc64.sh ARGUMENTS: the C compiler, for the ARM64 system in /arm64/dev
exec clang --target=aarch64-alpine-linux-musl --sysroot=/arm64/dev --gcc-toolchain=/arm64/dev/usr -fuse-ld=lld -Qunused-arguments "$@"
