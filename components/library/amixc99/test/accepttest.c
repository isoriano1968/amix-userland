/* accepttest.c -- a select()-driven TCP server with an O_NONBLOCK listener,
 * as sshd is, for amix_net.h's amix_accept() against libsocket's accept().
 *
 *   accepttest PORT [SECONDS]
 * built three times by "make test": accepttest-old calls libsocket's
 * accept() (stock), accepttest-blk the handshake with the listener blocking
 * (amixc99 2.1's amix_accept, which hung sshd in getmsg 2026-12-03),
 * accepttest-new amix_accept().  Every connection it accepts gets
 * "OK <n>\n" and is closed.  Each 5 s, and at the end (SECONDS, default
 * 600, or SIGINT/SIGTERM), one line on stdout:
 *   t=<s> accepted=<n> eagain=<n> aborted=<n> err=<n> strays=<n> late=<n>
 *   lost=<n> noack=<n> pend=<0|1> fds=<n> idle=<s>
 * eagain: accept() failed with EAGAIN although select() had called the
 * listener readable (libsocket's lost ack); aborted: ECONNABORTED (a client
 * reset its connection before it was taken: normal); strays, late, lost,
 * noack: amix_accept()'s events (amix_net.h); fds: open descriptors (a
 * leaked acceptor stream adds one each); idle: seconds since select() last
 * reported the listener readable.  A wedged listener shows idle growing
 * while the client on the PC (acceptload.py) sees connections without
 * "OK"; -blk instead stops printing (hung in getmsg; kill -9 it).
 * Exit status 0 if no accept failed with an error other than EAGAIN or
 * ECONNABORTED.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>

static unsigned long strays, late, lost, noack;
#define AMIX_ACCEPT_EVENT(fd, what, n) \
	(*(what) == 's' ? strays++ : *(what) == 'l' ? ((what)[1] == 'a' ? late++ : lost++) : \
	 *(what) == 'n' ? noack++ : 0)
#include "amix_net.h"

extern int listen(), setsockopt(), select();

#if defined(USE_AMIX_ACCEPT)
#define ACCEPT amix_accept
#define WHICH "amix_accept"
#define PENDING(s) amix_accept_pending(s)
#elif defined(USE_BLOCKING_ACCEPT)
/* amixc99 2.1's amix_accept: libsocket's accept() with O_NONBLOCK cleared
   while a T_CONN_IND is first at the stream head (stray acks taken off) */
static int
blk_accept(int s, struct sockaddr *a, int *n)
{
	struct pollfd p;
	struct strpeek pk;
	long ctl[64];
	char dat[16];
	int fl, r, e;

	if ((fl = fcntl(s, F_GETFL, 0)) < 0)
		return -1;
	p.fd = s;
	p.events = POLLRDNORM | POLLPRI;
	p.revents = 0;
	if (poll(&p, 1, 0) < 0)
		return -1;
	if ((p.revents & POLLPRI) && amix_net_get_hipri(s, ctl, sizeof ctl) > 0)
		strays++;
	if (!(p.revents & POLLRDNORM)) {
		errno = EAGAIN;
		return -1;
	}
	pk.ctlbuf.maxlen = sizeof ctl;
	pk.ctlbuf.len = 0;
	pk.ctlbuf.buf = (char *)ctl;
	pk.databuf.maxlen = sizeof dat;
	pk.databuf.len = 0;
	pk.databuf.buf = dat;
	pk.flags = 0;
	if (ioctl(s, I_PEEK, &pk) <= 0 || pk.ctlbuf.len < (int)sizeof(long) ||
	    ctl[0] != AMIX_NET_T_CONN_IND)
		return accept(s, a, n);
	if (fcntl(s, F_SETFL, fl & ~(O_NONBLOCK | O_NDELAY)) < 0)
		return -1;
	r = accept(s, a, n);
	e = errno;
	(void)fcntl(s, F_SETFL, fl);
	errno = e;
	return r;
}
#define ACCEPT blk_accept
#define WHICH "blocking accept (amixc99 2.1)"
#define PENDING(s) 0
#else
#define ACCEPT accept
#define WHICH "accept"
#define PENDING(s) 0
#endif

static volatile int stop;

static void
on_sig(int s)
{
	(void)s;
	stop = 1;
}

static int
open_fds(void)
{
	int fd, n = 0;

	for (fd = 0; fd < 256; fd++)
		if (fcntl(fd, F_GETFD, 0) >= 0)
			n++;
	return n;
}

int
main(int argc, char **argv)
{
	struct sockaddr_in sin;
	unsigned long accepted = 0, eagain = 0, aborted = 0, err = 0;
	time_t t0, last, lastread;
	int s, one = 1, secs;

	if (argc < 2) {
		fprintf(stderr, "usage: %s PORT [SECONDS]\n", argv[0]);
		return 2;
	}
	secs = argc > 2 ? atoi(argv[2]) : 600;
	signal(SIGINT, on_sig);
	signal(SIGTERM, on_sig);
	signal(SIGPIPE, SIG_IGN);
	if ((s = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
		perror("socket");
		return 1;
	}
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (char *)&one, sizeof one);
	memset(&sin, 0, sizeof sin);
	sin.sin_family = AF_INET;
	sin.sin_port = htons(atoi(argv[1]));
	sin.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(s, (struct sockaddr *)&sin, sizeof sin) < 0 || listen(s, 128) < 0) {
		perror("bind/listen");
		return 1;
	}
	fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);	/* as sshd.c's set_nonblock */
	printf("accepttest (%s) pid %ld port %s for %d s\n", WHICH, (long)getpid(), argv[1], secs);
	fflush(stdout);
	t0 = last = lastread = time(NULL);
	while (!stop && time(NULL) - t0 < secs) {
		fd_set r;
		struct timeval tv;
		time_t now;
		int n;

		FD_ZERO(&r);
		FD_SET(s, &r);
		tv.tv_sec = 1;
		tv.tv_usec = 0;
		n = select(s + 1, &r, NULL, NULL, &tv);
		now = time(NULL);
		/* a pending handshake: its late ack hides the listener from select() */
		if ((n > 0 && FD_ISSET(s, &r)) || PENDING(s)) {
			int first = n > 0 && FD_ISSET(s, &r);

			if (first)
				lastread = now;
			for (;;) {
				struct sockaddr_in from;
				int len = sizeof from, c;
				char msg[32];

				c = ACCEPT(s, (struct sockaddr *)&from, &len);
				if (c < 0) {
					if (errno == EAGAIN || errno == EWOULDBLOCK) {
						eagain += first;
					} else if (errno == ECONNABORTED) {
						aborted++;
						first = 0;
						continue;	/* the next indication */
					} else if (errno != EINTR) {
						err++;
						fprintf(stderr, "accept: %s\n", strerror(errno));
					}
					break;
				}
				first = 0;
				accepted++;
				sprintf(msg, "OK %lu\n", accepted);
				write(c, msg, strlen(msg));
				close(c);
			}
		}
		if (now - last >= 5 || stop) {
			printf("t=%ld accepted=%lu eagain=%lu aborted=%lu err=%lu strays=%lu late=%lu lost=%lu "
			       "noack=%lu pend=%d fds=%d idle=%ld\n", (long)(now - t0), accepted, eagain, aborted,
			       err, strays, late, lost, noack, PENDING(s) != 0, open_fds(), (long)(now - lastread));
			fflush(stdout);
			last = now;
		}
	}
	printf("end t=%ld accepted=%lu eagain=%lu aborted=%lu err=%lu strays=%lu late=%lu lost=%lu "
	       "noack=%lu pend=%d fds=%d idle=%ld\n", (long)(time(NULL) - t0), accepted, eagain, aborted,
	       err, strays, late, lost, noack, PENDING(s) != 0, open_fds(), (long)(time(NULL) - lastread));
	return err != 0;
}
