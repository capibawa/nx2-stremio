# make: the console program (nx2-stremio.nro) and the image (nx2-stremio.img), and of what they are made only what has changed since the last time
# make test: all tests, on this PC. make release: the files of a release, in out/release/. All else that is made goes to out/, too
SHELL := /bin/bash
# one order of files on every machine
export LC_ALL := C.UTF-8
.DELETE_ON_ERROR:
.SUFFIXES:
%: %.sh   # else make would write projects/chromium-nx/gx/lkl/config from config.sh

ready := $(shell mkdir -p out/log && bash build/sources.sh >&2)
ifneq ($(.SHELLSTATUS),0)
$(error stopped)
endif
# The console program has a date in it, by which it knows whether a trial that failed was its own. It is the commit's, so that a commit gives the same file
# anywhere, or the time of the build as long as there are changes that are not committed
commit := $(shell [ -n "$$(git status --porcelain)" ] || git log -1 --format=%ct)
$(if $(commit),$(shell echo $(commit) | cmp -s - out/log/commit || echo $(commit) > out/log/commit))
out/log/console: export SOURCE_DATE_EPOCH = $(or $(commit),$(shell date +%s))

files = $(shell find $(1) -type f -not -path '*/.git/*')
# $(call in,CONTAINER,COMMAND): a step. What it says is in out/log/STEP.log. The file out/log/STEP is there once it is done, with the time at which it began:
# what was edited in the meantime is newer, and the next make builds it
in = @echo "$$(date +%T) $(@F)"; touch $@.began; bash build/in.sh $(1) '$(2)' > $@.log 2>&1 || { tail -n 20 $@.log; exit 1; }; mv $@.began $@
L := out/log
GX := projects/chromium-nx/gx
LAYER := projects/android_translation_layer

all: nx2-stremio.nro nx2-stremio.img
nx2-stremio.nro: $L/console; cp out/gx/gx-nx2/$@ $@
nx2-stremio.img: $L/image; cp out/$@ $@
test: $L/test-gx $L/test-image $L/test-libc; bash build/in.sh tests 'bash test/all.sh $(only)'
release: all; bash build/in.sh tools 'bash build/release.sh'
.PHONY: all test release

# the containers, fetched before the first step in each
.SECONDARY:
$L/container-%: build/containers/%/image; @docker image inspect $$(cat $<) > /dev/null 2>&1 || docker pull $$(cat $<) && touch $@

# downloads, libraries and compilers. FFmpeg's patch is newer than what is made of it after each change in projects/ffmpeg (sources.sh)
$L/downloads: $L/container-tools build/downloads.sh build/console/font.py image/app; $(call in,tools,bash build/downloads.sh)
$L/fonts: $L/container-tools build/fonts.sh build/image/unhint.py; $(call in,tools,bash build/fonts.sh)
$L/icu: $L/downloads build/icu.sh build/image/icudata.py; $(call in,tools,bash build/icu.sh)
$L/libc: $L/container-tools build/libc.sh $(call files,src/libc); $(call in,tools,bash build/libc.sh)
$L/wolfssl: $L/downloads build/wolfssl.sh $(call files,projects/art_standalone/external/wolfssljni); $(call in,tools,bash build/wolfssl.sh)
$L/start: $L/wolfssl build/start.sh src/start.c $(GX)/gxhost.h $(GX)/guest/gxhost.c; $(call in,tools,bash build/start.sh)
$L/dex2oat: $L/downloads build/dex2oat.sh $(call files,projects/art_standalone/art); $(call in,tools,bash build/dex2oat.sh dex2oat)
$L/artcore: $L/dex2oat src/artcore.cc; $(call in,tools,bash build/dex2oat.sh hook)
$L/ffmpeg-console: $L/container-console build/ffmpeg.sh patches/ffmpeg.patch $(call files,src/hevc10); $(call in,console,bash build/ffmpeg.sh console)
$L/ffmpeg-pc: $L/container-tests build/ffmpeg.sh patches/ffmpeg.patch $(call files,src/hevc10); $(call in,tests,bash build/ffmpeg.sh pc)

# the Android layer: its Java, its C, and its compiled Java and that of the core library
$L/layer-java: $L/downloads build/layer.sh $(filter-out %.c %.h,$(call files,build/layer $(LAYER))); $(call in,tools,bash build/layer.sh java)
$L/layer-c: $L/layer-java $(GX)/gxhost.h $(GX)/guest/gxhost.c $(filter %.c %.h,$(call files,$(LAYER)/src)); $(call in,tools,bash build/layer.sh c)
$L/compile-core: $L/dex2oat $L/wolfssl build/compile.sh build/corejava.sh build/image/artpatch.py $(call files,build/compile projects/art_standalone/libcore/ojluni/src/main/java/java/util projects/art_standalone/libcore/libart/src/main/java/java/lang); $(call in,tools,bash build/compile.sh core)
$L/compile-layer: $L/compile-core $L/layer-java; $(call in,tools,bash build/compile.sh layer)

# what the console gets
$L/console: $(wildcard $L/commit) $L/ffmpeg-console $L/downloads build/console.sh build/disk.sh $(call files,build/console $(GX) projects/chromium-nx/nro/source); $(call in,console,bash build/console.sh)
$L/image: $L/fonts $L/icu $L/libc $L/start $L/artcore $L/layer-c $L/compile-layer $(GX)/version.h build/image.sh $(call files,image build/image); $(call in,tools,bash build/image.sh)

# what the tests get, and the one that needs Alpine's C library
$L/test-libc: $L/libc $(call files,test/libc); $(call in,tools,bash test/libc/run.sh)
$L/test-gx: $L/ffmpeg-pc $L/downloads build/pc.sh $(call files,$(GX)); $(call in,tests,bash build/pc.sh)
$L/compile-app: $L/compile-layer image/compiler; $(call in,tools,bash build/compile.sh app)
$L/test-server: $L/container-tests $L/downloads build/pretend.sh test/testca.py test/chain.py; $(call in,tests,bash build/pretend.sh)
$L/test-image: $L/image $L/compile-app $L/test-server build/image-test.sh test/fewrefs.py; $(call in,tools,bash build/image-test.sh)
