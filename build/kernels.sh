# both Linux kernels, and what is linked with them: the PC's gx (pc.sh), then the console program (console.sh)
set -e
cd /tmp/w; docker run --rm -v /tmp/w/gxsrc:/project -v /tmp/w/gxw:/work gx-bench bash /project/gx/build-lkl.sh > k6pc.log 2>&1 || { tail -5 k6pc.log; exit 1; }
bash build/pc.sh
rm -f gxw/linux-nx2/tools/lkl/lib/lkl.o gxw/linux-nx2/.config
bash build/console.sh
