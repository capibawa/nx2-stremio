# wolfssl-java.sh [SRC OUT]: Java's side of the TLS library (libwolfssljni.so) for arm64, into wolf/jni. art.patch has the change to it
R=${1:-/tmp/w/art/rel/external/wolfssljni}; O=${2:-/tmp/w/wolf/jni}; W=/tmp/w/wolf; mkdir -p $O
D=$(sed -n 's/^LOCAL_CFLAGS:= //p' $R/Android.mk)
[ -n "$D" ] || { echo "no flags in $R/Android.mk"; exit 1; }
bash /tmp/w/build/cc64.sh $D -Wall -fPIC -shared -Wl,-soname,libwolfssljni.so -Wl,-rpath,'${ORIGIN}' \
 -I$R/native -I$W/arm -I$W/wolfssl-5.9.6-stable -I/tmp/w/art/rel/libnativehelper/include/nativehelper -I/tmp/w/art/rel/libnativehelper/include_jni \
 -o $O/libwolfssljni.so $R/native/*.c -L$W/arm/src/.libs -l:libwolfssl.so.47.0.0 && ls -la $O/libwolfssljni.so
