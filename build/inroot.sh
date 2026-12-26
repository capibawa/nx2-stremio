# inroot.sh ROOT COMMAND...: runs COMMAND in the ARM64 system in the folder ROOT, with /proc and /dev. The two mounts end with the command: one that stayed would be deleted with ROOT
exec unshare --mount sh -ec 'mount --bind /proc "$0/proc"; mount --bind /dev "$0/dev"; exec chroot "$0" "$@"' "$@"
