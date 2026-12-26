# libc.sh: what Android's C library has and the layer's lacks: out/libc/shim.so (src/libc/shim.c), and libpthread_bio, out/libc/pthread.so (src/libc/pthread.c)
set -e; mkdir -p out/libc
bash build/cc64.sh -O2 -w -shared -fPIC -o out/libc/shim.so src/libc/shim.c -Wl,--no-as-needed -l:libc_bio.so.0
bash build/cc64.sh -O2 -Wall -shared -fPIC -Wl,-soname,libpthread_bio.so.0 -o out/libc/pthread.so src/libc/pthread.c
