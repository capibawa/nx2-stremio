# bionic.sh: out/bionic/libbionic.so, from projects/bionic_translation: the loader of the app's own libraries, and what Android's C library has and musl lacks
set -e; mkdir -p out/bionic
bash build/cc64.sh -O2 -Wall -Werror -shared -fPIC -Wl,-soname,libbionic.so -o out/bionic/libbionic.so projects/bionic_translation/*/*.c
