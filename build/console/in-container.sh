git config --global --add safe.directory '*'   # /project belongs to another user than this container's
# the kernel has in it when, by whom and where it was built: always the same, so that the same source gives the same file
export KBUILD_BUILD_TIMESTAMP="$(TZ=UTC git -C /work/linux log -1 --format=%cd --date=format-local:'%a %b %d %T UTC %Y')" KBUILD_BUILD_VERSION=1 KBUILD_BUILD_USER=nx2-stremio KBUILD_BUILD_HOST=build
SWITCH2=1 bash /project/gx/build-nx.sh
