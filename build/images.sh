# images.sh console|pc: the containers with the compilers
set -eE -o pipefail; cd "$(dirname "$0")/.."
case $1 in
console) docker build -t ounce-full build/docker/console; docker build -t atl-build build/docker/android
	# the console program has parts of libounce declared by hand (host_nx.c, cpuwin...): nothing else would tell of another version
	docker run --rm ounce-full dkp-pacman -Q libounce ouncevk > log/toolchain
	if [ -n "$NEW_PACKAGES" ]; then cp log/toolchain build/docker/console/versions; touch -r build/images.sh build/docker/console/versions   # not newer than log/images
	else diff build/docker/console/versions log/toolchain || { echo "The console's toolchain is not the tested one. To use it: NEW_PACKAGES=1 make"; exit 1; }; fi;;
pc) docker build -t gx-bench build/docker/pc
	c=$(docker create tonistiigi/binfmt:qemu-v10.2.3); docker cp $c:/usr/bin/qemu-aarch64 qemu-new; docker rm $c;;   # for runs: loses less memory with each thread than Debian's
esac
