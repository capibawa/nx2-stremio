# in.sh CONTAINER COMMAND: a command line in one of the containers (build/containers/), in this folder, which is /w there. chromium-nx's scripts know their
# own folder as /project and the one they build in as /work
cd "$(dirname "$0")/.."; mkdir -p out/gx
# the emulator that runs ARM64 programs, until this machine is started again
[ -e /proc/sys/fs/binfmt_misc/qemu-aarch64 ] || docker run --rm --privileged tonistiigi/binfmt:qemu-v10.2.3 --install arm64 > /dev/null || exit 1
ca=/etc/ssl/certs/ca-certificates.crt   # whom this machine trusts: behind some proxies nothing can be fetched without it
# --privileged: tools runs programs in folders with a system of their own (inroot.sh). --init: else Ctrl-C would leave the container at work
exec docker run --rm --init -e TINI_KILL_PROCESS_GROUP=1 --privileged --network host -e HTTPS_PROXY -e SOURCE_DATE_EPOCH -e GX_VERSION $([ ! -e $ca ] || echo -v $ca:$ca:ro) \
	-v "$PWD:/w" -v "$PWD/projects/chromium-nx:/project" -v "$PWD/out/gx:/work" -w /w $(cat build/containers/$1/image) bash -c "$2"
