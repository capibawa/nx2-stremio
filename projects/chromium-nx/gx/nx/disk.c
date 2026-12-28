/* disk.c - the images on the SD card, as disks of the kernel, and the root made of them. */
#include <errno.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "nx.h"
#include "gxhost.h"

/* Images on the SD card as disks of the kernel. The root is too big to copy into
 * memory and only read; the profile is the guest's /root and is written: what
 * the app keeps from one run to the next. They are used with the file system's
 * own calls: no stdio buffer to copy through, to seek in and to lose with the
 * program, and no lock, so that the kernel's requests do not wait on each
 * other. */
FsFile nx_root_image, nx_profile_image;
struct lkl_disk nx_root_disk = { .handle = &nx_root_image };
struct lkl_disk nx_profile_disk = { .handle = &nx_profile_image };

int nx_image_open(FsFile *image, const char *path, u32 mode)
{
	FsFileSystem *sd = fsdevGetDeviceFileSystem("sdmc");

	return sd && R_SUCCEEDED(fsFsOpenFile(sd, path + strlen("sdmc:"), mode, image));
}

/* As large as the profile's image has to be, for Stremio's app, its package
 * while it is unpacked, and what the app keeps. The one in the download is
 * smaller, and so are those of older versions, which have a sign-in to keep. */
int nx_profile_mounted;
/* Once the kernel has started: nothing may ask it anything before (the
 * watchdog did, while a first profile was being unpacked, and crashed on the
 * kernel's lock, which did not exist yet). */
volatile int nx_kernel_running;

static int image_capacity(struct lkl_disk disk, unsigned long long *res)
{
	s64 size = 0;
	Result rc = fsFileGetSize(disk.handle, &size);

	*res = size;
	return R_FAILED(rc) ? -1 : 0;
}

/* What the card costs: bytes read and the time spent reading them. */
uint64_t nx_disk_read_ns, nx_disk_read_bytes, nx_disk_reads;

/* A read in one, however many pieces of memory it is for: each is a request to
 * the system and to the card. A write is of one piece (lkl/virtio_blk.c). */
static int image_request(struct lkl_disk disk, struct lkl_blk_req *req)
{
	static __thread struct { void *data; size_t size; } whole;
	uint64_t t0 = host_now_ns(), done = 0;
	size_t len = 0;
	char *all, *at;
	Result rc;

	if (req->type == LKL_DEV_BLK_TYPE_WRITE) {
		rc = fsFileWrite(disk.handle, req->sector * 512, req->buf[0].iov_base, req->buf[0].iov_len, FsWriteOption_None);
		return R_FAILED(rc) ? LKL_DEV_BLK_STATUS_IOERR : LKL_DEV_BLK_STATUS_OK;
	}
	if (req->type != LKL_DEV_BLK_TYPE_READ)
		return LKL_DEV_BLK_STATUS_UNSUP;
	for (int i = 0; i < req->count; i++)
		len += req->buf[i].iov_len;
	if (req->count > 1 && whole.size < len) {
		free(whole.data);
		whole.data = memalign(0x1000, len);
		whole.size = whole.data ? len : 0;
		if (!whole.data)
			return LKL_DEV_BLK_STATUS_IOERR;
	}
	all = at = req->count > 1 ? whole.data : req->buf[0].iov_base;
	rc = fsFileRead(disk.handle, req->sector * 512, all, len, FsReadOption_None, &done);
	for (int i = 0; i < req->count && req->count > 1; at += req->buf[i++].iov_len)
		memcpy(req->buf[i].iov_base, at, req->buf[i].iov_len);
	__atomic_add_fetch(&nx_disk_read_bytes, done, __ATOMIC_RELAXED);
	__atomic_add_fetch(&nx_disk_reads, 1, __ATOMIC_RELAXED);
	__atomic_add_fetch(&nx_disk_read_ns, host_now_ns() - t0, __ATOMIC_RELAXED);
	return R_FAILED(rc) || done != len ? LKL_DEV_BLK_STATUS_IOERR : LKL_DEV_BLK_STATUS_OK;
}

/* gxhost.h. Through a buffer of ours: the system borrows the memory it reads
 * into, and the guest's own is not its to lend. */
long gx_card_app(void *data, long size, long at)
{
	static u8 piece[256 << 10] __attribute__((aligned(0x1000)));
	FsFile file;
	u64 done = 0;

	if (!nx_image_open(&file, GX_DIR "/stremio.apk", FsOpenMode_Read))
		return -1;
	if (size > (long)sizeof(piece))
		size = sizeof(piece);
	if (R_FAILED(fsFileRead(&file, at, piece, size, FsReadOption_None, &done)))
		done = 0;
	fsFileClose(&file);
	memcpy(data, piece, done);
	return done;
}

/* The kernel notes in the image that it found errors in it (EXT4_ERROR_FS). */
int nx_profile_damaged(void)
{
	uint8_t magic_state[4];   /* s_magic and s_state of the superblock */
	u64 done = 0;

	return serviceIsActive(&nx_profile_image.s) &&
	       R_SUCCEEDED(fsFileRead(&nx_profile_image, 1024 + 0x38, magic_state, 4, FsReadOption_None, &done)) &&
	       done == 4 && magic_state[0] == 0x53 && magic_state[1] == 0xef && (magic_state[2] & 2);
}

/* The guest's home: /root is the profile's image. */
char nx_old_profile_path[512];

static void mount_home(int disk)
{
	int err = -1;

	if (disk >= 0) {
		/* Before the root is the root: its /root is where the profile
		 * goes, and the device's name cannot be made on a root that is
		 * read-only. */
		static const char profile_node[] = "/gx-profile-disk";
		long args[6] = { LKL_AT_FDCWD, (long)profile_node, LKL_S_IFBLK | 0600 };
		uint32_t dev = 0;

		err = lkl_get_virtio_blkdev(disk, 0, &dev);
		args[3] = dev;
		if (!err)
			err = lkl_syscall(__lkl__NR_mknodat, args);
		/* A new file's contents go out with the journal's next commit (5 s),
		 * not up to half a minute later: closing the app ends this kernel
		 * too, and left such files empty, the sign-in among them. */
		if (!err)
			err = lkl_sys_mount((char *)profile_node, "/gx-root/root", "ext4", 0, "nodelalloc");
		if (err)
			host_log("gx: cannot mount %s (%d): nothing will be kept\n", nx_old_profile_path, err);
		else
			host_log("gx: what is to last is kept in %s\n", nx_old_profile_path);
		if (!err)
			gx_fill_disk("/gx-root/root", &nx_profile_disk);
	}
	nx_profile_mounted = !err;
	if (err && lkl_sys_mount("tmpfs", "/gx-root/root", "tmpfs", 0, "size=32m,mode=0755"))
		host_log("gx: no /root in memory either\n");
}

/* Under the name LKL's disk code looks for its default operations. */
struct lkl_dev_blk_ops lkl_dev_blk_ops = {
	.get_capacity = image_capacity,
	.request = image_request,
};

/* What a program expects around its files, whatever the root is made of. The
 * mount points have to exist already when the root is a read-only image. */
void nx_populate_root(void)
{
	static const char *const dirs[] = { "/proc", "/sys", "/dev", "/tmp", "/run", "/root" };
	static const struct {
		const char *path;
		int minor;
	} nodes[] = {
		{ "/dev/null", 3 }, { "/dev/zero", 5 }, { "/dev/full", 7 },
		{ "/dev/random", 8 }, { "/dev/urandom", 9 },
	};

	for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++)
		lkl_sys_mkdir(dirs[i], 0755);
	lkl_sys_mount("proc", "/proc", "proc", 0, NULL);
	lkl_sys_mount("sysfs", "/sys", "sysfs", 0, NULL);
	/* "tmpfs" is ramfs in a kernel without an MMU. */
	lkl_sys_mount("tmpfs", "/dev", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/tmp", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/run", "tmpfs", 0, NULL);
	if (!nx_profile_mounted)
		lkl_sys_mount("tmpfs", "/root", "tmpfs", 0, NULL);
	lkl_sys_mkdir("/dev/shm", 01777);
	for (size_t i = 0; i < sizeof(nodes) / sizeof(nodes[0]); i++)
		lkl_sys_mknod(nodes[i].path, LKL_S_IFCHR | 0666, 1 << 8 | nodes[i].minor);
	gx_seed_random();
}

const char *nx_export_path;   /* a guest file to copy to sdmc:/gx when the guest exits */

void nx_export_file(void)
{
	static char buf[1 << 16];
	const char *name = nx_export_path ? strrchr(nx_export_path, '/') : NULL;
	char host[512];
	FILE *out;
	long n;
	int in;

	if (!name)
		return;
	in = lkl_sys_open(nx_export_path, LKL_O_RDONLY, 0);
	if (in < 0) {
		host_log("gx: the guest left no %s\n", nx_export_path);
		return;
	}
	snprintf(host, sizeof(host), GX_DIR "%s", name);
	out = fopen(host, "wb");
	while (out && (n = lkl_sys_read(in, buf, sizeof(buf))) > 0)
		fwrite(buf, 1, n, out);
	if (out)
		fclose(out);
	host_log("gx: %s copied to %s\n", nx_export_path, host);
}

/* The root image, and in it the guest's home. */
void nx_mount_root(int disk_id, int profile_id)
{
	static const char node[] = "/gx-root-disk", mnt[] = "/gx-root";
	long mknod_args[6] = { LKL_AT_FDCWD, (long)node, LKL_S_IFBLK | 0600 };
	uint32_t dev = 0;
	int ret;

	/* By hand rather than with lkl_mount_dev(): LKL's wrappers pass
	 * the device number as a dev_t, which is 16 bits here and loses
	 * the major number of virtio disks. */
	ret = lkl_get_virtio_blkdev(disk_id, 0, &dev);
	mknod_args[3] = dev;
	if (!ret)
		ret = lkl_syscall(__lkl__NR_mknodat, mknod_args);
	if (!ret)
		ret = lkl_sys_mkdir(mnt, 0755);
	if (!ret)
		ret = lkl_sys_mount((char *)node, (char *)mnt, "squashfs", LKL_MS_RDONLY, NULL);
	/* Before the root is the root: its /root is where the profile
	 * goes, and nothing can be made on a root that is read-only. */
	if (!ret)
		mount_home(profile_id);
	if (!ret)
		ret = lkl_sys_chroot(mnt);
	if (!ret)
		ret = lkl_sys_chdir("/");
	if (ret) {
		host_log("gx: cannot mount %s (%d)\n", nx_root_image_name, ret);
		host_exit(1);
	}
	host_log("gx: root is %s\n", nx_root_image_name);
}
