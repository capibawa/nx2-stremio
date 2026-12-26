# disk.sh FILE [mke2fs options]: a disk for the app's data. It has a journal, because the app can be ended at any moment
# The same disk each time, for the same console program each time (it is in there): mke2fs takes its IDs and dates at random and from the clock. Blocks and
# features are as before, whatever the version of mke2fs: disks that are on consoles were made like this
export E2FSPROGS_FAKE_TIME=1766707200; id=6e78322d-7374-7265-6d69-6f2d64617461
rm -f $1; mke2fs -q -t ext4 -b 4096 -i 4096 -O ^orphan_file,^metadata_csum_seed -m 0 -J size=4 -U $id -E hash_seed=$id,root_owner=0:0,lazy_itable_init=0,lazy_journal_init=0 "${@:2}" $1 64M
