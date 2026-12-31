/*
 * nat.c without a kernel: this is the guest, with a small TCP of its own, and
 * the server on the other side. The host's send() can get stuck for a
 * connection, as the console's did after a jump in a film: whoever gives nat.c
 * a frame then held the kernel's only processor, and everything stood still.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/socket.h>
static ssize_t slow_send(int fd, const void *data, size_t len, int flags);
#define send slow_send
#include "nat.c"
#undef send

static int failures;
#define CHECK(ok, ...) do { if (!(ok)) { failures++; printf("wrong: " __VA_ARGS__); } } while (0)
void host_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); }

struct run { void (*run)(void *); void *arg; };
static void *run(void *p) { struct run r = *(struct run *)p; free(p); r.run(r.arg); return NULL; }
static unsigned long thread_create(void (*f)(void *), void *arg)
{
	struct run *r = malloc(sizeof(*r)); pthread_t t;
	*r = (struct run){ f, arg };
	if (pthread_create(&t, NULL, run, r)) return 0;
	pthread_detach(t);
	return 1;
}
struct lkl_host_operations lkl_host_ops = { thread_create };

/* Sends of this first byte get stuck until they are let go; those of a 'w' until
 * the server sees a connection end, as if they waited for its buffers. */
static uint64_t counted, ended;
static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t opened = PTHREAD_COND_INITIALIZER;
static int stuck_byte = -1, in_there;
static ssize_t slow_send(int fd, const void *data, size_t len, int flags)
{
	pthread_mutex_lock(&gate);
	if (len > 1 && *(const uint8_t *)data == stuck_byte) {
		in_there++;
		while (*(const uint8_t *)data == stuck_byte) pthread_cond_wait(&opened, &gate);
		in_there--;
	}
	pthread_mutex_unlock(&gate);
	if (len > 1 && *(const uint8_t *)data == 'w')
		while (!__atomic_load_n(&ended, __ATOMIC_SEQ_CST)) usleep(1000);
	return send(fd, data, len, flags);
}
static void set_stuck(int byte) { pthread_mutex_lock(&gate); stuck_byte = byte; pthread_cond_broadcast(&opened); pthread_mutex_unlock(&gate); }
static int stuck_now(void) { pthread_mutex_lock(&gate); int n = in_there; pthread_mutex_unlock(&gate); return n; }

/* ---------- the guest ---------- */
static struct lkl_netdev *nd;
static uint64_t longest_tx, longest_rx;
struct conn { uint16_t port; uint32_t seq, acked, ack; int open, reset, fin; uint64_t got, wrong; };
enum { CONNS = 8 };
static struct conn conns[CONNS];
static pthread_mutex_t guest = PTHREAD_MUTEX_INITIALIZER;
static uint16_t server_port;
static uint8_t pattern(uint64_t at) { return at * 7 + (at >> 8) * 13; }

static void give(struct conn *c, uint8_t flags, uint32_t seq, const uint8_t *data, size_t len)
{
	uint8_t frame[FRAME_MAX] = { 0 }, *ip = frame + 14, *tcp = ip + 20;
	struct iovec iov[2] = { { frame, 54 }, { frame + 54, len } };
	uint64_t since;

	put16(frame + 12, 0x0800); ip[0] = 0x45; put16(ip + 2, 40 + len); ip[9] = IPPROTO_TCP; put32(ip + 12, NAT_GUEST); put32(ip + 16, NAT_GATEWAY);
	put16(tcp, c->port); put16(tcp + 2, server_port); put32(tcp + 4, seq); put32(tcp + 8, c->ack); tcp[12] = 5 << 4; tcp[13] = flags; put16(tcp + 14, 65535);
	if (len) memcpy(tcp + 20, data, len);
	since = now_ms();
	nd->ops->tx(nd, iov, len ? 2 : 1);
	since = now_ms() - since;
	if (since > longest_tx) longest_tx = since;
}
static void take(const uint8_t *frame, size_t len)
{
	const uint8_t *tcp = frame + 34;
	uint32_t seq = get32(tcp + 4);
	size_t hdr = (tcp[12] >> 4) * 4, n = len - 34 - hdr;

	for (int i = 0; i < CONNS; i++) {
		struct conn *c = &conns[i];

		if (c->port != get16(tcp + 2)) continue;
		if (tcp[13] & TH_RST) { c->reset = 1; return; }
		if (tcp[13] & TH_SYN) { c->ack = seq + 1; c->acked = get32(tcp + 8); c->open = 1; give(c, TH_ACK, c->seq, NULL, 0); return; }
		if ((int32_t)(get32(tcp + 8) - c->acked) > 0) c->acked = get32(tcp + 8);
		if (seq == c->ack && (n || tcp[13] & TH_FIN)) {
			for (size_t k = 0; k < n; k++) c->wrong += tcp[hdr + k] != pattern(c->got + k);
			c->got += n; c->ack += n + !!(tcp[13] & TH_FIN); c->fin |= tcp[13] & TH_FIN;
		}
		if (n || tcp[13] & TH_FIN) give(c, TH_ACK, c->seq, NULL, 0);
	}
}
/* As LKL's virtio_net.c does. */
static void *poll_loop(void *arg)
{
	uint8_t a[100], b[FRAME_MAX];
	for (int what; !((what = nd->ops->poll(nd)) & LKL_DEV_NET_POLL_HUP);) {
		int n;
		for (;;) {
			struct iovec iov[2] = { { a, 100 }, { b + 100, FRAME_MAX - 100 } };
			uint64_t since = now_ms();
			n = nd->ops->rx(nd, iov, 2);
			since = now_ms() - since;
			pthread_mutex_lock(&guest);
			if (since > longest_rx) longest_rx = since;
			if (n > 0) { memcpy(b, a, 100); take(b, n); }
			pthread_mutex_unlock(&guest);
			if (n < 0) break;
		}
	}
	return NULL;
}
#define WITHIN(ms, what) ({ int ok = 0; for (uint64_t until = now_ms() + (ms); !ok && now_ms() < until; usleep(500)) { pthread_mutex_lock(&guest); ok = (what); pthread_mutex_unlock(&guest); } ok; })
static void open_one(struct conn *c, uint16_t port)
{
	pthread_mutex_lock(&guest); *c = (struct conn){ .port = port, .seq = 1000 }; give(c, TH_SYN, c->seq++, NULL, 0); pthread_mutex_unlock(&guest);
	CHECK(WITHIN(3000, c->open), "no connection from port %u\n", port);
}
/* Bytes that all begin a segment with the same one; again what is not acked. */
static int say(struct conn *c, int first, size_t len, int ms)
{
	uint8_t data[MSS]; uint32_t from, to;
	pthread_mutex_lock(&guest); from = c->seq; to = c->seq += len; pthread_mutex_unlock(&guest);
	memset(data, first, sizeof(data));
	for (uint64_t until = now_ms() + ms; now_ms() < until;) {
		pthread_mutex_lock(&guest);
		if ((int32_t)(c->acked - from) > 0) from = c->acked;
		for (uint32_t at = from; at != to && at - from < 40 * MSS;) { size_t n = to - at < MSS ? to - at : MSS; give(c, TH_ACK | TH_PSH, at, data, n); at += n; }
		int done = from == to || c->reset;
		pthread_mutex_unlock(&guest);
		if (done) return !c->reset;
		usleep(3000);
	}
	return 0;
}

/* ---------- the server: 'g' and any other in a line of 10 are asked for 8 MB, all else is counted ---------- */
static void *serve(void *p)
{
	int fd = (int)(long)p; static __thread uint8_t data[65536]; ssize_t n;
	while ((n = recv(fd, data, sizeof(data), 0)) > 0) {
		if (data[0] != 'g') { __atomic_fetch_add(&counted, n, __ATOMIC_SEQ_CST); continue; }
		for (uint64_t at = 0; at < 8 << 20; at += sizeof(data)) {
			for (size_t i = 0; i < sizeof(data); i++) data[i] = pattern(at + i);
			for (size_t off = 0; off < sizeof(data); off += n) if ((n = send(fd, data + off, sizeof(data) - off, MSG_NOSIGNAL)) <= 0) goto out;
		}
	}
out:	close(fd); __atomic_fetch_add(&ended, 1, __ATOMIC_SEQ_CST);
	return NULL;
}
static void *server(void *p) { for (int fd; (fd = accept((int)(long)p, NULL, NULL)) >= 0;) { pthread_t t; pthread_create(&t, NULL, serve, (void *)(long)fd); pthread_detach(t); } return NULL; }

int main(void)
{
	struct sockaddr_in sa = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) }; socklen_t len = sizeof(sa);
	int listener = socket(AF_INET, SOCK_STREAM, 0); pthread_t t, poller; uint8_t mac[6]; uint64_t since;

	setvbuf(stdout, NULL, _IOLBF, 0); alarm(50);
	bind(listener, (struct sockaddr *)&sa, sizeof(sa)); listen(listener, 16); getsockname(listener, (struct sockaddr *)&sa, &len); server_port = ntohs(sa.sin_port);
	pthread_create(&t, NULL, server, (void *)(long)listener);
	nd = nat_create(htonl(INADDR_LOOPBACK), 0, mac);
	pthread_create(&poller, NULL, poll_loop, NULL);

	/* Both ways, whole and in order. */
	open_one(&conns[0], 5000); open_one(&conns[1], 5001);
	CHECK(say(&conns[0], 'g', 10, 2000), "the question is not acked\n");
	CHECK(say(&conns[1], 'u', 3 << 20, 15000), "3 MB are not taken\n");
	CHECK(WITHIN(15000, conns[0].got == 8 << 20), "8 MB do not arrive\n");
	CHECK(!conns[0].wrong, "%lu bytes are wrong\n", (unsigned long)conns[0].wrong);
	CHECK(WITHIN(2000, __atomic_load_n(&counted, __ATOMIC_SEQ_CST) == 3 << 20), "the server has %lu of 3 MB\n", (unsigned long)counted);

	/* A send that waits for a connection the guest closes after it, as in a jump
	 * in a film: it does not take long, nothing is lost and nothing comes twice. */
	open_one(&conns[6], 5006); open_one(&conns[7], 5007);
	uint64_t before = __atomic_load_n(&counted, __ATOMIC_SEQ_CST);
	since = now_ms();
	pthread_mutex_lock(&guest); uint8_t w[600]; memset(w, 'w', sizeof(w)); give(&conns[6], TH_ACK | TH_PSH, conns[6].seq, w, sizeof(w)); give(&conns[7], TH_RST, conns[7].seq, NULL, 0); pthread_mutex_unlock(&guest);
	CHECK(say(&conns[6], 'w', 600, 3000), "the send that waited is not acked\n");
	CHECK(now_ms() - since < 300, "it took %lu ms\n", (unsigned long)(now_ms() - since));
	CHECK(say(&conns[6], 'w', 1 << 20, 5000), "that connection does not go on\n");
	CHECK(WITHIN(2000, __atomic_load_n(&counted, __ATOMIC_SEQ_CST) - before == 600 + (1 << 20)), "the server has %lu\n", (unsigned long)(counted - before));
	__atomic_store_n(&ended, 0, __ATOMIC_SEQ_CST);

	/* A send that is stuck: nobody waits for it, the connection that loads goes on, others can send, and after five seconds it is given up. */
	open_one(&conns[2], 5002); open_one(&conns[3], 5003);
	CHECK(say(&conns[3], 'g', 10, 2000), "the question is not acked\n");
	set_stuck('x'); pthread_mutex_lock(&guest); longest_tx = longest_rx = 0; pthread_mutex_unlock(&guest); since = now_ms();
	say(&conns[2], 'x', 31, 20);
	CHECK(WITHIN(1000, stuck_now() == 1), "nothing is stuck\n");
	CHECK(say(&conns[1], 'u', 1 << 20, 1500), "others cannot send meanwhile\n");
	CHECK(!conns[2].reset, "it is given up too soon\n");
	CHECK(WITHIN(STUCK_MS + 2000, conns[2].reset), "the stuck connection is not given up\n");
	CHECK(now_ms() - since >= STUCK_MS, "it is given up too soon\n");
	CHECK(WITHIN(8000, conns[3].got == 8 << 20 && !conns[3].wrong), "the other connection stops at %lu\n", (unsigned long)conns[3].got);
	CHECK(say(&conns[1], 'u', 1 << 20, 5000), "others cannot send\n");
	open_one(&conns[4], 5004);
	CHECK(say(&conns[4], 'u', 1 << 20, 5000), "a new connection cannot send\n");
	CHECK(longest_tx < 100 && longest_rx < 100, "the kernel waited %lu and %lu ms\n", (unsigned long)longest_tx, (unsigned long)longest_rx);
	/* It comes back: its socket is closed then, and only that one. */
	CHECK(!__atomic_load_n(&ended, __ATOMIC_SEQ_CST), "a socket was closed while in use\n");
	set_stuck(-1);
	CHECK(WITHIN(2000, __atomic_load_n(&ended, __ATOMIC_SEQ_CST) == 1), "its socket is not closed\n");
	CHECK(say(&conns[4], 'u', 1 << 20, 5000), "a connection ended with it\n");

	/* The guest closes a connection whose send is stuck, as the player does. */
	open_one(&conns[5], 5005);
	set_stuck('y'); say(&conns[5], 'y', 31, 20);
	CHECK(WITHIN(1000, stuck_now() == 1), "nothing is stuck\n");
	pthread_mutex_lock(&guest); give(&conns[5], TH_RST, conns[5].seq, NULL, 0); pthread_mutex_unlock(&guest);
	usleep(500000); set_stuck(-1);
	CHECK(WITHIN(2000, __atomic_load_n(&ended, __ATOMIC_SEQ_CST) == 2), "the closed connection stays open\n");
	CHECK(say(&conns[4], 'u', 1 << 20, 5000), "others cannot send after that\n");

	nd->ops->poll_hup(nd); pthread_join(poller, NULL);
	shutdown(listener, SHUT_RDWR); pthread_join(t, NULL); close(listener);
	nd->ops->free(nd);
	puts(failures ? "FAIL" : "PASS");
	return failures != 0;
}
