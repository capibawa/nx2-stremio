# inroot.sh ROOT COMMAND...: runs COMMAND in the ARM64 system in the folder ROOT, with this machine's /proc and /dev. Nobody else sees
# these two mounts, and they end with the command: one that stayed would let "rm -rf /tmp/w" empty the machine's own /dev
exec unshare --mount sh -ec 'mount --bind /proc "$0/proc"; mount --bind /dev "$0/dev"; exec chroot "$0" "$@"' "$@"
