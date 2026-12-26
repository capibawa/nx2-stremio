# libc.sh: what Android's C library has and the layer's lacks, for ARM64: a64/shim64.so (src/libc/shim.c), and libpthread_bio, a64/pthread64.so (src/libc/pthread.c)
set -e; cd "$(dirname "$0")/.."
bash build/cc64.sh -O2 -w -shared -fPIC -o a64/shim64.so src/libc/shim.c -Wl,--no-as-needed -l:libc_bio.so.0
bash build/cc64.sh -O2 -Wall -shared -fPIC -Wl,-soname,libpthread_bio.so.0 -o a64/pthread64.so src/libc/pthread.c
