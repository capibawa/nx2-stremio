# vulkan.sh [WALK...]: walks (walk.sh) with menus that GTK draws with Vulkan, as on the console; in the others Cairo draws them. The driver here needs no GPU, but
# much time: the walk `vulkan` waits for the film, and has long pauses. It crashes when its code is over 4 GB from its data, so there are few pools of memory
set -e; export LKL=/work/linux-pc/tools/lkl FFMPEG=$PWD/out/ffmpeg/pc SHADERS=$PWD/out/shaders OUT=/work/gx-vulkan
bash projects/chromium-nx/gx/build-pc.sh hello > out/test/vulkan-build 2>&1 || { tail out/test/vulkan-build; exit 1; }
export MALLOC_ARENA_MAX=4 GX=$OUT/gx XENV=GSK_RENDERER=vulkan VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json GALLIVM_PERF=nopt MESA_SHADER_CACHE_DIR=/work/mesa FILM=tiny.mkv
exec bash test/walk.sh ${@:-vulkan}
