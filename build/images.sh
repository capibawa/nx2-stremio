# images.sh console|pc: the containers with the compilers
set -eE -o pipefail; cd "$(dirname "$0")/.."
case $1 in
console) docker build -t ounce-full build/docker/console; docker build -t atl-build build/docker/android;;
pc) docker build -t gx-bench build/docker/pc
	c=$(docker create tonistiigi/binfmt:qemu-v10.2.3); docker cp $c:/usr/bin/qemu-aarch64 qemu-new; docker rm $c;;   # for runs: loses less memory with each thread than Debian's
esac
