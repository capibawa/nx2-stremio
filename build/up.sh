# up.sh: what a restart of the machine ends: Docker, where nothing else starts it, and the emulator that runs ARM64 programs outside of Docker
cd "$(dirname "$0")/.."
if ! docker info > /dev/null 2>&1; then
	setsid nohup dockerd > log/dockerd.log 2>&1 &
	for i in {1..30}; do sleep 1; docker info > /dev/null 2>&1 && break; done
fi
[ -e /proc/sys/fs/binfmt_misc/register ] || mount -t binfmt_misc none /proc/sys/fs/binfmt_misc || exit 1
[ -e /proc/sys/fs/binfmt_misc/qemu-aarch64 ] || docker run --rm --privileged tonistiigi/binfmt:qemu-v10.2.3 --install arm64 > /dev/null
