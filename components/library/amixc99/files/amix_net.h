/* amix_net.h -- accept() for non-blocking listeners on AMIX's libsocket.
 *
 * AMIX's sockets are libsocket on TPI streams (sockmod over /dev/tcp).  Its
 * accept() takes the T_CONN_IND with getmsg(), sends T_CONN_RES and then
 * waits in _s_is_ok() for the T_OK_ACK, an M_PCPROTO message.  _s_is_ok()
 * clears O_NDELAY for that wait, but not O_NONBLOCK: on an O_NONBLOCK
 * listener (OpenSSH's sshd, every select()-driven server) the wait is a
 * non-blocking getmsg().  When the ack is not at the stream head yet,
 * accept() fails with EAGAIN, the acceptor stream it opened is never closed
 * (the client is connected to nobody: no banner), and the late T_OK_ACK
 * stays at the listener's stream head.  While a high-priority message waits
 * there, the stream head reports POLLPRI only, never POLLRDNORM, and libc's
 * select() asks for POLLRDNORM: the listener never looks readable again.
 * New TCP connections complete in the kernel and nobody accepts them until
 * the server is restarted.
 *
 * amix_accept() is accept() made safe for that:
 *   - poll(POLLRDNORM|POLLPRI, 0) first; a high-priority message nobody
 *     asked for (a stray ack) is taken off with getmsg(RS_HIPRI) and handed
 *     to AMIX_ACCEPT_STRAY(fd, ctl_len) (define it before including this
 *     file to log it; it should never happen once every accept goes through
 *     here);
 *   - nothing normal queued on a non-blocking listener: -1, EAGAIN, without
 *     calling libsocket at all;
 *   - the first normal message is peeked (I_PEEK): a T_CONN_IND, and only
 *     then, O_NONBLOCK and O_NDELAY are cleared for the call, so libsocket's
 *     own getmsg() of that T_CONN_IND (it is there) and its wait for the ack
 *     are blocking, then the flags are put back (errno kept).  Anything else
 *     (a T_DISCON_IND of a connection that went away before it was taken)
 *     goes to accept() with the flags as they are: it sends no T_CONN_RES,
 *     so there is no ack to wait for, and it must not block for the next
 *     client;
 * A blocking listener calls accept() as before, after the stray check.
 * One thread per listener, as libsocket itself assumes.
 *
 * A header, not a member of libamixc99.so.1: that library calls only what
 * libc.so.1 exports, and accept() is libsocket's.  The program that includes
 * this links -lsocket anyway.  gcc 2.7 and gcc 14 alike.
 */
#ifndef AMIX_NET_H
#define AMIX_NET_H

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/poll.h>
#include <stropts.h>
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>

/* TPI's T_CONN_IND (<sys/tihdr.h>, which needs the kernel's <sys/stream.h>) */
#define AMIX_NET_T_CONN_IND 11

/* AMIX's <sys/socket.h> declares none of libsocket's functions */
extern int accept();

#ifndef AMIX_ACCEPT_STRAY
#define AMIX_ACCEPT_STRAY(fd, ctl_len) ((void)0)
#endif

/* take every high-priority message off fd's stream head; 0, or -1 (errno) */
static __inline__ int
amix_net_drain_hipri(int fd)
{
	char ctl[256], dat[256];
	struct strbuf c, d;
	int flags, r;

	do {
		c.maxlen = sizeof ctl;
		c.len = 0;
		c.buf = ctl;
		d.maxlen = sizeof dat;
		d.len = 0;
		d.buf = dat;
		flags = RS_HIPRI;
		r = getmsg(fd, &c, &d, &flags);
		if (r < 0)
			return errno == EAGAIN ? 0 : -1;
		AMIX_ACCEPT_STRAY(fd, c.len);
	} while (r & (MORECTL | MOREDATA));
	return 0;
}

/* is the first message at fd's stream head a T_CONN_IND? */
static __inline__ int
amix_net_conn_ind_first(int fd)
{
	long ctl[64];
	char dat[16];
	struct strpeek pk;

	pk.ctlbuf.maxlen = sizeof ctl;
	pk.ctlbuf.len = 0;
	pk.ctlbuf.buf = (char *)ctl;
	pk.databuf.maxlen = sizeof dat;
	pk.databuf.len = 0;
	pk.databuf.buf = dat;
	pk.flags = 0;
	if (ioctl(fd, I_PEEK, &pk) <= 0)
		return 0;
	return pk.ctlbuf.len >= (int)sizeof(long) && ctl[0] == AMIX_NET_T_CONN_IND;
}

static __inline__ int
amix_accept(int s, struct sockaddr *addr, int *addrlen)
{
	struct pollfd p;
	int fl, r, e, n;

	if ((fl = fcntl(s, F_GETFL, 0)) < 0)
		return -1;
	for (n = 0;; n++) {
		p.fd = s;
		p.events = POLLRDNORM | POLLPRI;
		p.revents = 0;
		if (poll(&p, 1, 0) < 0)
			return -1;
		if (!(p.revents & POLLPRI) || n >= 8)
			break;
		/* nobody waits for an ack outside accept(): a stray one */
		if (amix_net_drain_hipri(s) < 0)
			return -1;
	}
	if (!(fl & (O_NONBLOCK | O_NDELAY)))
		return accept(s, addr, addrlen);
	if (!(p.revents & POLLRDNORM)) {
		errno = EAGAIN;
		return -1;
	}
	if (!amix_net_conn_ind_first(s))
		return accept(s, addr, addrlen);
	if (fcntl(s, F_SETFL, fl & ~(O_NONBLOCK | O_NDELAY)) < 0)
		return -1;
	r = accept(s, addr, addrlen);
	e = errno;
	(void)fcntl(s, F_SETFL, fl);
	errno = e;
	return r;
}

#endif /* AMIX_NET_H */
