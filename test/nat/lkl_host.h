/* What nat.c needs of LKL, for test.c. */
#include <stdint.h>
#include <sys/uio.h>
struct lkl_netdev;
struct lkl_dev_net_ops { int (*tx)(struct lkl_netdev *, struct iovec *, int), (*rx)(struct lkl_netdev *, struct iovec *, int), (*poll)(struct lkl_netdev *); void (*poll_hup)(struct lkl_netdev *), (*free)(struct lkl_netdev *); };
struct lkl_netdev { struct lkl_dev_net_ops *ops; };
enum { LKL_DEV_NET_POLL_RX = 1, LKL_DEV_NET_POLL_TX = 2, LKL_DEV_NET_POLL_HUP = 4 };
extern struct lkl_host_operations { unsigned long (*thread_create)(void (*run)(void *), void *arg); } lkl_host_ops;
