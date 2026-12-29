# vulkan.sh [WALK...]: walks (walk.sh) with menus that GTK draws with Vulkan, as on the console; in the others Cairo draws them. The driver here needs no GPU, but
# much time: the walk `vulkan` waits for the film, and has long pauses
set -e; export LKL=/work/linux-pc/tools/lkl FFMPEG=$PWD/out/ffmpeg/pc SHADERS=$PWD/out/shaders OUT=/work/gx-vulkan
D="mesa-vulkan-drivers:arm64 libvulkan1:arm64 libvulkan-dev"
[[ -e /usr/lib/aarch64-linux-gnu/libvulkan_lvp.so && -e /usr/include/vulkan ]] || apt-get install -y --no-install-recommends $D > out/test/vulkan-driver 2>&1 ||
	{ apt-get update && apt-get install -y --no-install-recommends $D; } > out/test/vulkan-driver 2>&1 || { tail out/test/vulkan-driver; exit 1; }   # until the container has them
bash projects/chromium-nx/gx/build-pc.sh hello > out/test/vulkan-build 2>&1 || { tail out/test/vulkan-build; exit 1; }
export GX=$OUT/gx XENV=GSK_RENDERER=vulkan VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json GALLIVM_PERF=nopt MESA_SHADER_CACHE_DIR=/work/mesa FILM=tiny.mkv
exec bash test/walk.sh ${@:-vulkan}
