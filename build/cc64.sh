# cc64.sh ARGUMENTS: this machine's C compiler, for the ARM64 system in a64/atldev
S=$(cd "$(dirname "$0")/.." && pwd)/a64/atldev; exec clang --target=aarch64-alpine-linux-musl --sysroot=$S --gcc-toolchain=$S/usr -fuse-ld=lld -Qunused-arguments "$@"
