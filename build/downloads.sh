# downloads.sh: out/downloads/: Stremio's app, what the Java is compiled with (Android's own interfaces are under Google's SDK licence), the time zones, the
# sources of wolfSSL and of ART's assembler, a font; and the kernel's in out/gx/linux
set -eE -o pipefail; mkdir -p out/downloads; cd out/downloads
get() { # ADDRESS FILE SHA-256: only a whole file gets its name
	! echo "$3  $2" | sha256sum -c --status 2> /dev/null || return 0
	curl --retry 5 -sSfL -o $2.part $1 || curl --retry 5 -sSfL -o $2.part ${1/#$M/https://repo1.maven.org/maven2}
	echo "$3  $2.part" | sha256sum -c; mv $2.part $2
}
M=https://maven-central.storage-download.googleapis.com/maven2   # Google's copy of Maven Central, which itself refuses one request after another from some networks
G=https://dl.google.com/android/repository
read -r url size sum < ../../image/usr/share/stremio/app; get $url stremio.apk $sum
get $M/org/ow2/asm/asm/9.7/asm-9.7.jar asm.jar adf46d5e34940bdf148ecdd26a9ee8eea94496a72034ff7141066b3eea5c4e9d
get $M/org/ow2/asm/asm-tree/9.7/asm-tree-9.7.jar asm-tree.jar 62f4b3bc436045c1acb5c3ba2d8ec556ec3369093d7f5d06c747eb04b56d52b1
get $M/gnu/getopt/java-getopt/1.0.13/java-getopt-1.0.13.jar getopt.jar f09dc6369ffc4fe4362cbd49b6ac6c4a7471375ac5d884c71b0a625a889c38c4
get https://dl.google.com/android/maven2/com/android/tools/r8/9.6.3/r8-9.6.3.jar r8.jar 1b6a1ae2e088c7821256c71e1e5df7b0d0b1e4ed397bede779bfe116754895ac
get $G/platform-34-ext7_r03.zip android-34.zip 16fdb74c55e59ae3ef52def135aec713508467bd56d7dabcd8c9be31fa8b20f3
get $G/platform-24_r02.zip android-24.zip f268f5945c6ece7ea95c1c252067280854d2a20da924e22ae4720287df8bdbc9
unzip -p android-34.zip android-34/android.jar > android-34.jar; unzip -p android-24.zip '*/android.jar' > android-24.jar
get https://raw.githubusercontent.com/unicode-org/icu-data/6eac2f4d349d9f4a0825103bb41845d8e5ab7add/tzdata/icunew/2026f/44/be/zoneinfo64.res zoneinfo64.res 5c54fde4fee978f2d21b2c375edbf1fae8c2b7d520f9b09c7944a8cedc13c655
get https://github.com/Linaro/vixl/archive/refs/tags/8.0.0.tar.gz vixl.tar.gz 6aebbebcd9b66686ea246b450af529e1fc50fe25209522cc9ab42beae2377d38; tar xzf vixl.tar.gz
get https://github.com/wolfSSL/wolfssl/archive/v5.9.6-stable/wolfssl-5.9.6-stable.tar.gz wolfssl.tar.gz e22c032dd03c637f27907b56284d5f17cd3d811ec149fe25cefc6909179a56a2; tar xzf wolfssl.tar.gz
# the start screen's font, two weights of it
get https://raw.githubusercontent.com/google/fonts/d50d12f162efc7bde4ce60f64b03949c56c9f317/ofl/jost/Jost%5Bwght%5D.ttf jost.ttf 6343b70971000b04c5d401c96ae08ce371086135e999d5e1e1413039c0213076
for w in 400 500; do python3 -I ../../build/console/font.py jost.ttf $w jost-$w.ttf; done
cd ../gx; linux=276e63de237518350ec16a2773e138a2d1dd3ff2; [ -d linux/.git ] || git init -q linux
if [ "$(git -C linux rev-parse -q --verify HEAD)" != $linux ]; then
	git -C linux fetch -q --depth 1 https://github.com/lkl/linux $linux; rm -rf linux-*; git -C linux update-ref --no-deref HEAD $linux   # each kernel build makes a worktree of its own
fi
