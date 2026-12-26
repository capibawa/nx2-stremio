git config --global --add safe.directory '*'
export LINUX=/work/linux-pc LKL=/work/linux-pc/tools/lkl
[ -d $LINUX ] || { git -C /work/linux worktree prune; git -C /work/linux worktree add -q --detach $LINUX HEAD; } || exit 1
cd /work; bash /project/gx/build-lkl.sh && bash /project/gx/build-pc.sh hello threads 2>&1
