# downloads.sh: what the Java is compiled with (Android's own interfaces are under Google's SDK licence), the source of the kernel and of ART's assembler
set -eE -o pipefail; cd "$(dirname "$0")/.."
get() { # ADDRESS FILE SHA-256: only a whole file gets its name
	! echo "$3  $2" | sha256sum -c --status 2> /dev/null || return 0
	curl --retry 5 -sSfL --create-dirs -o $2.part $1 || curl --retry 5 -sSfL -o $2.part ${1/#$M/https://repo1.maven.org/maven2}
	echo "$3  $2.part" | sha256sum -c; mv $2.part $2
}
M=https://maven-central.storage-download.googleapis.com/maven2   # Google's copy of Maven Central, which itself refuses one request after another from some networks
G=https://dl.google.com/android/repository
get $M/org/ow2/asm/asm/9.7/asm-9.7.jar atlb/jars/asm-9.7.jar adf46d5e34940bdf148ecdd26a9ee8eea94496a72034ff7141066b3eea5c4e9d
get $M/org/ow2/asm/asm-tree/9.7/asm-tree-9.7.jar atlb/jars/asm-tree-9.7.jar 62f4b3bc436045c1acb5c3ba2d8ec556ec3369093d7f5d06c747eb04b56d52b1
get $M/gnu/getopt/java-getopt/1.0.13/java-getopt-1.0.13.jar atlb/jars/java-getopt-1.0.13.jar f09dc6369ffc4fe4362cbd49b6ac6c4a7471375ac5d884c71b0a625a889c38c4
get $G/platform-34-ext7_r03.zip sdk/34.zip 16fdb74c55e59ae3ef52def135aec713508467bd56d7dabcd8c9be31fa8b20f3
[ -s sdk/24.zip ] || { curl --retry 5 -sSfL -o sdk/24.zip.part $G/platform-24_r02.zip; mv sdk/24.zip.part sdk/24.zip; }
mkdir -p sdk/android-34; unzip -p sdk/34.zip android-34/android.jar > sdk/android-34/android.jar; unzip -p sdk/24.zip '*/android.jar' > sdk/android-24.jar
echo "4c438bf1b3d4e6104faccc62e1ffe95ef197b88055497b540a871349e93c8685  sdk/android-24.jar" | sha256sum -c
get https://github.com/Linaro/vixl/archive/refs/tags/8.0.0.tar.gz art/vixl.tar.gz 6aebbebcd9b66686ea246b450af529e1fc50fe25209522cc9ab42beae2377d38; tar xzf art/vixl.tar.gz -C art
linux=276e63de237518350ec16a2773e138a2d1dd3ff2; [ -d gxw/linux/.git ] || git init -q gxw/linux
if [ "$(git -C gxw/linux rev-parse -q --verify HEAD)" != $linux ]; then
	git -C gxw/linux fetch -q --depth 1 https://github.com/lkl/linux $linux; rm -rf gxw/linux-*; git -C gxw/linux update-ref --no-deref HEAD $linux   # each kernel build makes a worktree of its own
fi
