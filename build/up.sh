# after a reboot of the machine: Docker, and ARM64 programs outside it
pgrep -x dockerd > /dev/null || { rm -f /var/run/docker.pid; setsid nohup dockerd > /tmp/w/dockerd.log 2>&1 & sleep 5; }
[ -e /proc/sys/fs/binfmt_misc/register ] || mount -t binfmt_misc none /proc/sys/fs/binfmt_misc
# the kernel opens the emulator at once, and all.sh fetches it only after its first call of this script
[ ! -e /tmp/w/qemu-aarch64-static ] || [ -e /proc/sys/fs/binfmt_misc/qemu-aarch64 ] || printf '%s' ':qemu-aarch64:M::\x7fELF\x02\x01\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\x00\xb7\x00:\xff\xff\xff\xff\xff\xff\xff\x00\xff\xff\xff\xff\xff\xff\xff\xff\xfe\xff\xff\xff:/tmp/w/qemu-aarch64-static:F' > /proc/sys/fs/binfmt_misc/register
