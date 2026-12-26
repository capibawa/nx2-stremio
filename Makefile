# make: the console program (nx2-stremio.nro) and the image (nx2-stremio.img), and of what they are made only what has changed since the last time
# make pc: what the tests in test/ need. make release: the files of a release. What each step says is in log/
SHELL := /bin/bash
# one order of files on every machine
export LC_ALL := C.UTF-8
# for docker run: else Ctrl-C would leave the container at work in a folder that the next make uses
export STOP := --init -e TINI_KILL_PROCESS_GROUP=1
.DELETE_ON_ERROR:
.SUFFIXES:
%: %.sh   # else make would write gxsrc/gx/lkl/config from config.sh

ready := $(shell mkdir -p log a64 ff gxw mock start/test; { bash build/sources.sh && bash build/up.sh; } >&2)
ifneq ($(.SHELLSTATUS),0)
$(error stopped)
endif
# The console program has a date in it, by which it knows whether a trial that failed was its own. It is the commit's, so that a commit gives the same file
# anywhere, or the time of the build as long as there are changes that are not committed
commit := $(shell [ -n "$$(git status --porcelain)" ] || git log -1 --format=%ct)
$(if $(commit),$(shell echo $(commit) | cmp -s - log/commit || echo $(commit) > log/commit))
nx2-stremio.nro: export SOURCE_DATE_EPOCH = $(or $(commit),$(shell date +%s))

files = $(shell find $(1) -type f -not -path '*/.git/*')
# a file gets the time at which its step began: what was edited in the meantime is newer, and the next make builds it
run = @echo "$$(date +%T) $@"; l=log/$(subst /,-,$(@:log/%=%)); touch $$l.began; { $(1); } > $$l.log 2>&1 || { tail -20 $$l.log; exit 1; }; touch -r $$l.began $@
B := atlb/b
O := a64/aot/tmp/o

all: nx2-stremio.nro nx2-stremio.img
pc: gxw/gx-out/gx gxw/app-test.sqfs
release: all; bash build/release.sh
.PHONY: all pc release

# where from: containers with compilers, Alpine's packages, downloads
log/images: $(call files,build/docker/console build/docker/android) build/images.sh; $(call run,bash build/images.sh console)
log/images-pc: $(call files,build/docker/pc) build/images.sh; $(call run,bash build/images.sh pc)
log/downloads: build/downloads.sh; $(call run,bash build/downloads.sh)
log/alpine: build/alpine.sh build/roots.sh build/devdeps; $(call run,bash build/alpine.sh)
log/fonts: build/fonts.sh build/image/unhint.py; $(call run,bash build/fonts.sh)
apk/tv.apk: image/app build/app.sh; $(call run,bash build/app.sh)

# libraries and compilers. FFmpeg's patch is newer than what is made of it after each change in ff/ffmpeg-9.1 (sources.sh)
icu/libicuuc.so: log/images log/alpine apk/tv.apk build/icu.sh build/image/icudata.py; $(call run,bash build/icu.sh)
a64/pthread64.so: log/alpine build/libc.sh $(call files,src/libc); $(call run,bash build/libc.sh)
wolf/arm/src/libwolfssl.la: log/alpine build/wolfssl.sh build/wolfssl-configure.sh; $(call run,bash build/wolfssl.sh)
wolf/jni/libwolfssljni.so: wolf/arm/src/libwolfssl.la build/wolfssl-java.sh $(call files,art/rel/external/wolfssljni/native); $(call run,bash build/wolfssl-java.sh)
start/stremio-start: wolf/arm/src/libwolfssl.la build/start.sh src/start.c gxsrc/gx/gxhost.h gxsrc/gx/guest/gxhost.c; $(call run,bash build/start.sh)
art/out/dex2oat: log/images log/downloads log/alpine build/dex2oat.sh $(call files,art/rel/art); $(call run,bash build/dex2oat.sh dex2oat && cp art/out/dex2oat a64/aot/tmp/d2o)
art/out/libartcore.so: art/out/dex2oat src/artcore.cc; $(call run,bash build/dex2oat.sh hook)
ff/nx/lib/libavcodec.a: log/images build/ffmpeg-console.sh patches/ffmpeg.patch $(call files,src/hevc10); $(call run,bash build/ffmpeg-console.sh)
ff/pc/lib/libavcodec.a: log/images-pc build/ffmpeg-pc.sh patches/ffmpeg.patch $(call files,src/hevc10); $(call run,bash build/ffmpeg-pc.sh)

# the Android layer: its Java, its C, and its compiled Java and that of the core library
$(B)/api-impl.jar: log/images log/downloads log/alpine apk/tv.apk build/java.sh $(filter-out %.c %.h,$(call files,build/java atlsrc)); $(call run,bash build/java.sh)
$(B)/libtranslation_layer_main.so: $(B)/api-impl.jar build/layer.py gxsrc/gx/gxhost.h gxsrc/gx/guest/gxhost.c $(filter %.c %.h,$(call files,atlsrc/src)); $(call run,python3 -I build/layer.py)
$(O)/core.odex: art/out/dex2oat build/compile.sh build/image/artpatch.py $(call files,build/compile); $(call run,bash build/compile.sh core)
$(O)/api-impl.odex: $(O)/core.odex $(B)/api-impl.jar; $(call run,bash build/compile.sh layer)
$(O)/stremio-tv.odex: $(O)/api-impl.odex apk/tv.apk image/compiler; $(call run,bash build/compile.sh app)

# what the console gets
nx2-stremio.nro: $(wildcard log/commit) ff/nx/lib/libavcodec.a log/downloads build/console.sh build/disk.sh $(call files,build/console gxsrc/gx gxsrc/nro/source); $(call run,bash build/console.sh)
nx2-stremio.img: log/fonts icu/libicuuc.so a64/pthread64.so wolf/jni/libwolfssljni.so start/stremio-start art/out/libartcore.so $(B)/libtranslation_layer_main.so \
	$(O)/api-impl.odex gxsrc/gx/version.h build/image.sh $(call files,image build/image); $(call run,bash build/image.sh)

# what the tests get
gxw/gx-out/gx: ff/pc/lib/libavcodec.a log/downloads build/pc.sh $(call files,build/pc gxsrc/gx); $(call run,bash build/pc.sh)
gxw/testcore.so: apk/tv.apk build/pretend.sh test/testca.py test/chain.py; $(call run,bash build/pretend.sh)
gxw/app-test.sqfs: nx2-stremio.img $(O)/stremio-tv.odex gxw/testcore.so build/image-test.sh; $(call run,bash build/image-test.sh)
