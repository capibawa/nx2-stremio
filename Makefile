# make: the console program (nx2-stremio.nro) and the image (nx2-stremio.img), and of what they are made only what has changed since the last time
# make test: all tests, on this PC. make release: the files of a release, in out/release/. All else that is made goes to out/, too
SHELL := /bin/bash
# one order of files on every machine
export LC_ALL := C.UTF-8
.DELETE_ON_ERROR:
.SUFFIXES:
%: %.sh   # else make would write projects/chromium-nx/gx/lkl/config from config.sh

$(shell mkdir -p out/log)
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
ART := projects/art_standalone

all: nx2-stremio.nro nx2-stremio.img
nx2-stremio.nro: $L/console; cp out/gx/gx-nx2/$@ $@
nx2-stremio.img: $L/image; cp out/$@ $@
test: $L/shaders $L/test-gx $L/test-image $L/test-libc $L/test-java; bash build/in.sh tests 'bash test/all.sh $(only)'
release: all; bash build/in.sh tools 'bash build/release.sh'
.PHONY: all test release

# the containers, fetched before the first step in each
.SECONDARY:
$L/container-%: build/containers/%/image; @docker image inspect $$(cat $<) > /dev/null 2>&1 || docker pull $$(cat $<) && touch $@

# downloads, libraries and compilers
$L/downloads: $L/container-tools build/downloads.sh build/console/font.py image/usr/share/stremio/app; $(call in,tools,bash build/downloads.sh)
$L/fonts: $L/downloads build/fonts.sh image/usr/share/atl/system/etc/fonts.xml $(call files,build/fonts); $(call in,tools,bash build/fonts.sh)
$L/icu: $L/art build/icu.sh build/image/icudata.py; $(call in,tools,bash build/icu.sh)
$L/bionic: $L/container-tools build/bionic.sh $(call files,projects/bionic_translation); $(call in,tools,bash build/bionic.sh)
$L/wolfssl: $L/downloads build/wolfssl.sh $(call files,$(ART)/external/wolfssljni); $(call in,tools,bash build/wolfssl.sh)
$L/start: $L/wolfssl build/start.sh src/start.c $(GX)/gxhost.h $(GX)/guest/gxhost.c $(GX)/guest/host_functions.h; $(call in,tools,bash build/start.sh)
$L/art: $L/downloads $L/bionic build/art.sh $(filter-out %.java,$(call files,$(addprefix $(ART)/,art bionic external/fdlibm incfs libandroidfw libbase libcore libnativehelper libziparchive system))); $(call in,tools,bash build/art.sh)
$L/corejava: $L/downloads build/corejava.sh $(filter-out %.c %.cpp %.h %.S,$(call files,$(ART)/libcore $(ART)/external)); $(call in,tools,bash build/corejava.sh)
$L/ffmpeg-console: $L/container-console build/ffmpeg.sh $(call files,projects/ffmpeg src/hevc10); $(call in,console,bash build/ffmpeg.sh console)
$L/ffmpeg-pc: $L/container-tests build/ffmpeg.sh $(call files,projects/ffmpeg src/hevc10); $(call in,tests,bash build/ffmpeg.sh pc)

# the Android layer: its Java, its C; what the core library has to have for it and for the app; and the compiled Java of both libraries
$L/layer-java: $L/downloads $L/corejava $L/bionic build/layer.sh $(filter-out %.c %.h,$(call files,build/layer $(LAYER))); $(call in,tools,bash build/layer.sh java)
$L/layer-c: $L/layer-java $(GX)/gxhost.h $(GX)/vulkan_functions.h $(call files,$(GX)/guest) $(filter %.c %.h,$(call files,$(LAYER)/src)); $(call in,tools,bash build/layer.sh c)
$L/shrink: $L/art $L/wolfssl $L/layer-c build/shrink.sh $(call files,build/shrink); $(call in,tools,bash build/shrink.sh)
out/java/core.jar: $L/shrink;   # only written when it is another
$L/compile-core: $L/art out/java/core.jar build/compile.sh $(call files,build/compile); $(call in,tools,bash build/compile.sh core)
$L/compile-layer: $L/compile-core $L/layer-java; $(call in,tools,bash build/compile.sh layer)

# what the console gets
$L/shaders: $L/container-tools build/shaders.sh $(call files,$(GX)/shaders); $(call in,tools,bash build/shaders.sh)
$L/console: $(wildcard $L/commit) $L/ffmpeg-console $L/downloads $L/shaders build/console.sh build/disk.sh $(call files,build/console $(GX)); $(call in,console,bash build/console.sh)
$L/image: $L/fonts $L/icu $L/start $L/layer-c $L/compile-layer $(GX)/version.h build/image.sh $(call files,image build/image); $(call in,tools,bash build/image.sh)

# what the tests get, and the two that need Alpine's C library or its compiler
$L/test-java: $L/image $(call files,test/java); $(call in,tools,bash test/java/run.sh)
$L/test-libc: $L/bionic $(call files,test/libc); $(call in,tools,bash test/libc/run.sh)
$L/test-gx: $L/ffmpeg-pc $L/downloads build/pc.sh $(call files,$(GX)); $(call in,tests,bash build/pc.sh)
$L/compile-app: $L/compile-layer image/usr/share/stremio/compiler; $(call in,tools,bash build/compile.sh app)
$L/test-server: $L/container-tests $L/downloads build/pretend.sh test/testca.py test/chain.py; $(call in,tests,bash build/pretend.sh)
$L/test-image: $L/image $L/compile-app $L/test-server build/image-test.sh; $(call in,tools,bash build/image-test.sh)
