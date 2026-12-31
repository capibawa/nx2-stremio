/* Changed in December 2026 to run Stremio on the Switch 2. */
/* network.c - the console's network, for the kernel's network card (nat.c). */
#include <arpa/inet.h>
#include <string.h>
#include "nx.h"
#include "nat.h"

/* The device has to exist before the kernel starts. Returns its id, or a
 * negative value: the guest then runs without a network. */
int nx_net_add(void)
{
	u32 addr = 0, mask = 0, gateway = 0, dns = 0, dns2 = 0;
	struct lkl_netdev_args args;
	struct lkl_netdev *nd;
	static uint8_t mac[6];
	int id, resolvers;

	{
		/* More room than libnx asks for by default: the system gives
		 * out sockets from a store whose size comes from these numbers,
		 * and a guest can want a hundred where the default gave about
		 * twenty (ENOBUFS after that). Small buffers for each socket to
		 * start with, which the NAT's own make up for, and a store
		 * sized for large ones. */
		SocketInitConfig config = *socketGetDefaultInitConfig();
		Result rc;
		u32 usual;

		config.tcp_tx_buf_size = 0x4000;
		config.tcp_rx_buf_size = 0x8000;
		config.tcp_tx_buf_max_size = 0x100000;
		config.tcp_rx_buf_max_size = 0x400000;   /* nat.c's TCP_LARGE fits in */
		config.sb_efficiency = 8;
		/* A session for each call at the same time: one is always
		 * waiting for something to arrive, and nat.c may have some that
		 * do not come back (MAX_STUCK). */
		usual = config.num_bsd_sessions;
		config.num_bsd_sessions = 8;
		rc = socketInitialize(&config);
		if (R_FAILED(rc)) {
			host_log("gx: no %u sessions for sockets (%#x): %u\n", config.num_bsd_sessions, rc, usual);
			config.num_bsd_sessions = usual;
			rc = socketInitialize(&config);
		}
		if (R_FAILED(rc)) {
			host_log("gx: no sockets with room for many connections (%#x): the usual ones\n", rc);
			rc = socketInitializeDefault();
		}
		if (R_FAILED(rc)) {
			host_log("gx: no sockets, no network\n");
			return -1;
		}
	}
	if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
		nifmGetCurrentIpConfigInfo(&addr, &mask, &gateway, &dns, &dns2);
		nifmExit();
	}
	resolvers = !!dns + !!dns2;
	if (!dns)
		dns = inet_addr("1.1.1.1");
	nd = nat_create(dns, dns2, mac);
	memset(&args, 0, sizeof(args));
	args.mac = mac;
	id = nd ? lkl_netdev_add(nd, &args) : -1;
	host_log("gx: network device %d, %d resolvers from the console\n", id, resolvers);
	if (nx_profiling)
		nx_log_server_start();
	return id;
}

void nx_net_up(int id)
{
	int ifindex = lkl_netdev_get_ifindex(id);
	int ret = ifindex < 0 ? ifindex : lkl_if_up(ifindex);

	lkl_if_up(1); /* lo */
	if (!ret)
		ret = lkl_if_set_ipv4(ifindex, htonl(NAT_GUEST), NAT_PREFIX);
	if (!ret)
		ret = lkl_set_ipv4_gateway(htonl(NAT_GATEWAY));
	if (ret)
		host_log("gx: cannot configure the network (%d)\n", ret);
}
