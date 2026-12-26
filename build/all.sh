# all.sh: after setup.sh, everything that is made only once or for the first time, in the order in which it is needed.
# A finished step leaves a mark in /tmp/w/first/. After a failure, start this again: it goes on with that step
set -eE -o pipefail
cd /tmp/w; mkdir -p first
trap '[ $? = 0 ] || echo "$now failed, see /tmp/w/first/$now.log"' EXIT
step() { now=$1; if [ ! -e first/$1.done ]; then echo "$(date +%T) $1"; $1 > first/$1.log 2>&1; touch first/$1.done; fi; }
get() { [ -s $2 ] || { curl -sSfL --create-dirs -o $2.part $1; echo "$3  $2.part" | sha256sum -c; mv $2.part $2; }; }   # ADDRESS FILE SHA-256: only a whole file gets its name

images() {
	bash build/up.sh
	docker build -t ounce-full build/docker/console; docker build -t gx-bench build/docker/pc; docker build -t atl-build build/docker/android
	docker run --rm gx-bench cat /usr/bin/qemu-aarch64-static > qemu-aarch64-static; chmod +x qemu-aarch64-static
	c=$(docker create tonistiigi/binfmt:qemu-v10.2.3); docker cp $c:/usr/bin/qemu-aarch64 qemu-new; docker rm $c   # for runs: loses less memory with each thread
	bash build/up.sh
}
downloads() {   # what the Java is compiled with (Android's own interfaces are under Google's SDK licence), the source of the kernel and of ART's assembler
	M=https://repo1.maven.org/maven2 G=https://dl.google.com/android/repository
	get $M/org/ow2/asm/asm/9.7/asm-9.7.jar atlb/jars/asm-9.7.jar adf46d5e34940bdf148ecdd26a9ee8eea94496a72034ff7141066b3eea5c4e9d
	get $M/org/ow2/asm/asm-tree/9.7/asm-tree-9.7.jar atlb/jars/asm-tree-9.7.jar 62f4b3bc436045c1acb5c3ba2d8ec556ec3369093d7f5d06c747eb04b56d52b1
	get $M/gnu/getopt/java-getopt/1.0.13/java-getopt-1.0.13.jar atlb/jars/java-getopt-1.0.13.jar f09dc6369ffc4fe4362cbd49b6ac6c4a7471375ac5d884c71b0a625a889c38c4
	get $G/platform-34-ext7_r03.zip sdk/34.zip 16fdb74c55e59ae3ef52def135aec713508467bd56d7dabcd8c9be31fa8b20f3
	[ -s sdk/24.zip ] || { curl -sSfL -o sdk/24.zip.part $G/platform-24_r02.zip; mv sdk/24.zip.part sdk/24.zip; }
	mkdir -p sdk/android-34; unzip -p sdk/34.zip android-34/android.jar > sdk/android-34/android.jar; unzip -p sdk/24.zip '*/android.jar' > sdk/android-24.jar
	echo "4c438bf1b3d4e6104faccc62e1ffe95ef197b88055497b540a871349e93c8685  sdk/android-24.jar" | sha256sum -c
	get https://github.com/Linaro/vixl/archive/refs/tags/8.0.0.tar.gz art/vixl.tar.gz 6aebbebcd9b66686ea246b450af529e1fc50fe25209522cc9ab42beae2377d38; tar xzf art/vixl.tar.gz -C art
	[ -d gxw/linux/.git ] || git init -q gxw/linux
	git -C gxw/linux fetch -q --depth 1 https://github.com/lkl/linux 276e63de237518350ec16a2773e138a2d1dd3ff2; git -C gxw/linux checkout -q FETCH_HEAD
}
roots() {   # a64/atl: Alpine's packages for the image; a64/atldev: with headers, for this machine's compiler; a64/aot: where the Java is compiled
	docker run --rm --network host -e HTTPS_PROXY -v /etc/ssl/certs/ca-certificates.crt:/ca.crt:ro -v /tmp/w/a64:/o -v /tmp/w/build:/b:ro alpine:edge sh /b/roots.sh
	cp -a a64/atl/. a64/aot/; mkdir -p a64/aot/{tmp,proc,dev} a64/atldev/{tmp,proc,dev}
	for d in aot atldev; do chroot a64/$d /bin/busybox --install -s; done
	bash build/fonts.sh; bash build/icu.sh
}
libraries() {
	bash build/libc.sh; bash build/wolfssl.sh; bash build/wolfssl-java.sh; bash build/start.sh
	bash build/dex2oat.sh dex2oat hook; cp art/out/dex2oat a64/aot/tmp/d2o
	bash build/ffmpeg-console.sh; bash build/ffmpeg-pc.sh; test -s ff/nx/lib/libavcodec.a; test -s ff/pc/lib/libavcodec.a
}
pretend() {   # the pretend server's certificates and the copy of Stremio's core that trusts them, for runs on a PC
	unzip -p apk/tv.apk lib/arm64-v8a/libstremio_core_kotlin.so > first/core.so
	python3 test/testca.py first/core.so gxw/testcore.so; python3 test/chain.py
	curl -sSfL -o mock/cinemeta.json https://v3-cinemeta.strem.io/manifest.json
}
java() {
	bash build/java.sh
	bash build/compile.sh core layer app; ls a64/aot/tmp/o/{core,api-impl,stremio-tv}.odex
}
program() { bash build/kernels.sh; }
image() { bash build/image.sh; }

for s in images downloads roots libraries pretend java program image; do step $s; done
