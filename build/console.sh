# console.sh: the console program, nx2-stremio.nro: menus of 1080p, FFmpeg from build/ffmpeg-console.sh. Its version is gx/version.h's, or GX_VERSION
cd "$(dirname "$0")/.."; TOP=$PWD; python3 -I build/console/icon.py gxw/icon.jpg || exit 1
# the disk for the app's data at the first start; the console program makes it larger (host_nx.c, PROFILE_SIZE)
bash build/disk.sh gxw/home-new.ext4 && gzip -9nc gxw/home-new.ext4 > gxw/empty-disk.gz || exit 1
docker run --rm $STOP -e GX_1080P=1 -e FFMPEG=/ff -e GX_VERSION -e SOURCE_DATE_EPOCH -e ICON=/work/icon.jpg -e EMPTY_DISK=/work/empty-disk.gz -v $TOP/ff/nx:/ff:ro \
	-v $TOP/gxsrc:/project -v $TOP/gxw:/work -v $TOP/build/console/in-container.sh:/r.sh:ro ounce-full bash /r.sh > nx.log 2>&1 || { tail -5 nx.log; exit 1; }
cp gxw/gx-nx2/nx2-stremio.nro . && ls -la nx2-stremio.nro
