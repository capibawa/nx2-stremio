# pc.sh: the console program for the tests on a PC (in the container tests): out/gx/gx-out/gx
set -eE -o pipefail; export LINUX=/work/linux-pc LKL=/work/linux-pc/tools/lkl
# the kernel's folder has the names of the compiler's headers in it: another compiler needs a new one
aarch64-linux-gnu-gcc --version | cmp -s - /work/linux-pc.compiler || { rm -rf /work/linux-pc; aarch64-linux-gnu-gcc --version > /work/linux-pc.compiler; }
[ -d $LINUX ] || { git -C /work/linux worktree prune; git -C /work/linux worktree add -q --detach $LINUX HEAD; }
cd /work; bash /project/gx/build-lkl.sh; FFMPEG=/w/out/ffmpeg/pc bash /project/gx/build-pc.sh hello threads disk
