# console.sh: the console program, nx2-stremio.nro (in the container console): menus of 1080p. Its version is gx/version.h's, or GX_VERSION
set -eE -o pipefail; O=/w/out/console; mkdir -p $O
gcc -O2 -Iprojects/chromium-nx/gx build/console/icon.c projects/chromium-nx/gx/beam.c -o $O/icon -lm; $O/icon > $O/icon.ppm
python3 -Ic "from PIL import Image; Image.open('$O/icon.ppm').resize((256, 256), Image.LANCZOS).save('$O/icon.jpg', quality=95, subsampling=0)"
# the disk for the app's data at the first start; the console program makes it larger (nx/disk.c, PROFILE_SIZE)
bash build/disk.sh $O/empty-disk.ext4; gzip -9nc $O/empty-disk.ext4 > $O/empty-disk.gz
# the kernel has in it when, by whom and where it was built: always the same, so that the same source gives the same file
export KBUILD_BUILD_TIMESTAMP="$(TZ=UTC git -C out/gx/linux log -1 --format=%cd --date=format-local:'%a %b %d %T UTC %Y')" KBUILD_BUILD_VERSION=1 KBUILD_BUILD_USER=nx2-stremio KBUILD_BUILD_HOST=build
# its folder has the names of the compiler's headers in it: another compiler needs a new one
C=/opt/devkitpro/devkitA64/bin/aarch64-none-elf-gcc; $C --version | cmp -s - /work/linux-nx2.compiler || { rm -rf /work/linux-nx2 /work/gx-nx2; $C --version > /work/linux-nx2.compiler; }
GX_1080P=1 FFMPEG=/w/out/ffmpeg/console ICON=$O/icon.jpg EMPTY_DISK=$O/empty-disk.gz SHADERS=/w/out/shaders \
	START_FONT_MEDIUM=/w/out/downloads/jost-500.ttf START_FONT_REGULAR=/w/out/downloads/jost-400.ttf bash /project/gx/build-nx.sh
