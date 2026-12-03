/* amix_net.h -- accept() that never sleeps without a bound, on AMIX's libsocket.
 *
 * AMIX's sockets are libsocket on TPI streams (sockmod over /dev/tcp).  Its
 * accept() takes the T_CONN_IND with getmsg(), opens and binds an acceptor
 * stream, sends T_CONN_RES down the listener with I_FDINSERT and then waits
 * in _s_is_ok() for the T_OK_ACK, an M_PCPROTO message, with
 * getmsg(RS_HIPRI).  That wait has no bound:
 *   - _s_is_ok() clears O_NDELAY for it but not O_NONBLOCK.  On an
 *     O_NONBLOCK listener (sshd's, every select()-driven server) the getmsg
 *     fails with EAGAIN when the ack is not at the stream head yet: accept()
 *     returns EAGAIN, the acceptor it opened is never closed (the client is
 *     connected to nobody: no banner), and the late T_OK_ACK stays at the
 *     listener's stream head.  While a high-priority message waits there the
 *     stream head reports POLLPRI only, never POLLRDNORM, and libc's select()
 *     asks for POLLRDNORM: the listener never looks readable again.
 *   - With the listener blocking (amixc99 2.1's amix_accept cleared
 *     O_NONBLOCK for the call) the same getmsg sleeps until an M_PCPROTO
 *     comes, retries on EINTR (so SIGTERM cannot end it either), and normal
 *     messages (the next clients' T_CONN_IND) do not wake it.  When the ack
 *     does not come the server hangs in getmsg for good: sshd 2026-12-03,
 *     truss "getmsg(10, ..., 0x00000000, ...) (sleeping...)", "did not stop,
 *     killing" at restart.
 *   - The stream head keeps one M_PCPROTO: one that arrives while another
 *     waits there is freed (strrput), so an old stray ack also eats the next.
 * The kernel's side (2.1_unix, disassembled): T_CONN_RES goes through
 * sockmod's write service procedure (sockmodwsrv, deferred), tcp_state
 * answers every one at once with T_OK_ACK, or T_ERROR_ACK TBADSEQ when the
 * client reset the connection before it was taken (tcp sends the listener no
 * T_DISCON_IND for it: the pending connection has no stream), and the ack
 * comes up through sockmod's read service procedure (sockmodrsrv).  So a
 * reset client alone does not take the ack away; where it goes when it does
 * not come is not known yet (the events below say how often, and whether
 * late, lost or never).
 *
 * amix_accept() does the TPI handshake itself, the listener staying
 * non-blocking throughout (a blocking listener is switched to O_NONBLOCK
 * for the call and waits for a connection in poll(), the only unbounded
 * wait, as accept() must):
 *   - a high-priority message at the listener's stream head that no
 *     handshake waits for (a stray ack) is taken off first, with
 *     getmsg(RS_HIPRI), and reported (AMIX_ACCEPT_EVENT "stray");
 *   - the first normal message is taken with a non-blocking getmsg: a
 *     T_CONN_IND, or something else (T_DISCON_IND: the indication went
 *     away), which is dropped: -1, ECONNABORTED;
 *   - the acceptor is socket() + bind() to the any address (libsocket's own
 *     acceptor is an anonymous bind too), so libsocket knows the descriptor;
 *     its user-level state says "not connected", and libsocket's send/recv
 *     ask sockmod again (_s_getudata) when it says so;
 *   - T_CONN_RES goes down with I_FDINSERT (non-blocking), then the ack is
 *     waited for with poll(POLLPRI) for at most AMIX_ACCEPT_ACK_MS:
 *     T_OK_ACK: the acceptor is returned; T_ERROR_ACK: the acceptor is
 *     closed, -1, ECONNABORTED (TBADSEQ: the client reset the connection
 *     before it was taken) or the error tcp gave;
 *   - no ack in time: the handshake stays pending, the acceptor open (a
 *     T_CONN_RES still queued in sockmod points at its queue; closing it
 *     would leave tcp a freed queue), -1 and EAGAIN (ECONNABORTED for a
 *     blocking listener).  Every later call looks for the ack first and
 *     returns that acceptor when it is there; when sockmod already shows it
 *     connected (getpeername) the ack was lost at the stream head and the
 *     acceptor is returned as well.  No new T_CONN_RES goes down while one
 *     is pending: an ack could not be told from the other.  A server must
 *     call amix_accept() again for a listener while amix_accept_pending()
 *     says so, readable or not: the late ack hides the listener from
 *     select() (see above).
 *   - a connection that cannot be taken (no descriptor, I_FDINSERT failed)
 *     is refused with T_DISCON_REQ, so it does not stay in tcp's queue.
 * Nothing goes to the listener's sockmod but the T_CONN_RES (poll, getmsg
 * and I_PEEK end at the stream head; no getsockname()), so a stuck sockmod
 * cannot hang the caller in an ioctl either.  An indication from another
 * family than AF_INET (AF_UNIX: sockmod's descriptor passing) goes to
 * libsocket's accept() as it is.
 *
 * AMIX_ACCEPT_EVENT(fd, "what", n), defined before including this file,
 * sees what should not happen: "stray" (n = control bytes), "late" (an ack
 * after 1 s or more) and "lost" (n = ms the ack was waited for in all),
 * "noack" (n = ms; the handshake goes pending, said once), "refused"
 * (n = errno), "other" (n = the primitive taken off and dropped).
 * AMIX_ACCEPT_ACK_MS (5000) is the bound of one call's wait.
 *
 * A header: static functions with the pending handshakes in a static table
 * (AMIX_ACCEPT_MAXPEND listeners), so one source file of a program does
 * every amix_accept() of a listener.  libamixc99.so.1 calls only what
 * libc.so.1 exports, accept() and socket() are libsocket's: the program
 * links -lsocket -lnsl anyway.  gcc 2.7 and gcc 14 alike.
 */
#ifndef AMIX_NET_H
#define AMIX_NET_H

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/poll.h>
#include <stropts.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>

/* TPI (<sys/tihdr.h> needs the kernel's <sys/stream.h>; <tiuser.h> errors) */
#define AMIX_NET_T_CONN_RES	1
#define AMIX_NET_T_DISCON_REQ	2
#define AMIX_NET_T_CONN_IND	11
#define AMIX_NET_T_DISCON_IND	13
#define AMIX_NET_T_ERROR_ACK	18
#define AMIX_NET_T_OK_ACK	19
#define AMIX_NET_TBADSEQ	7
#define AMIX_NET_TSYSERR	8

/* AMIX's <sys/socket.h> declares none of libsocket's functions */
extern int accept(), socket(), bind(), getsockname(), getpeername();

#ifndef AMIX_ACCEPT_EVENT
#define AMIX_ACCEPT_EVENT(fd, what, n) ((void)0)
#endif
#ifndef AMIX_ACCEPT_ACK_MS
#define AMIX_ACCEPT_ACK_MS 5000
#endif
#ifndef AMIX_ACCEPT_MAXPEND
#define AMIX_ACCEPT_MAXPEND 8
#endif

/* a handshake whose ack did not come in time */
struct amix_net_pend {
	int lfd;		/* listener, -1: free */
	int afd;		/* acceptor, open */
	long ms;		/* ack waited for so far */
	int srclen;
	long src[8];		/* the T_CONN_IND's address */
};

static __inline__ struct amix_net_pend *
amix_net_pend_tab(void)
{
	static struct amix_net_pend tab[AMIX_ACCEPT_MAXPEND];
	static int init;
	int i;

	if (!init) {
		for (i = 0; i < AMIX_ACCEPT_MAXPEND; i++)
			tab[i].lfd = -1;
		init = 1;
	}
	return tab;
}

static __inline__ struct amix_net_pend *
amix_net_pend_find(int s)
{
	struct amix_net_pend *t = amix_net_pend_tab();
	int i;

	for (i = 0; i < AMIX_ACCEPT_MAXPEND; i++)
		if (t[i].lfd == s)
			return &t[i];
	return 0;
}

/* is a handshake on listener s waiting for its ack?  Then call amix_accept()
   for s again soon (a second, say) even if select() does not call it readable */
static __inline__ int
amix_accept_pending(int s)
{
	return amix_net_pend_find(s) != 0;
}

/* take the high-priority message off fd's stream head into ctl (whole
   longs, 0-terminated past its end); its length, 0: none, -1: error */
static __inline__ int
amix_net_get_hipri(int fd, long *ctl, int max)
{
	char dat[64];
	struct strbuf c, d;
	int flags, r, len;

	memset(ctl, 0, max);
	c.maxlen = max - (int)sizeof(long);
	c.len = 0;
	c.buf = (char *)ctl;
	d.maxlen = sizeof dat;
	d.len = 0;
	d.buf = dat;
	flags = RS_HIPRI;
	r = getmsg(fd, &c, &d, &flags);
	if (r < 0)
		return errno == EAGAIN ? 0 : -1;
	len = c.len > 0 ? c.len : 1;
	while (r & (MORECTL | MOREDATA)) {	/* the rest of a long one */
		long junk[32];
		struct strbuf jc, jd;

		jc.maxlen = sizeof junk;
		jc.buf = (char *)junk;
		jd.maxlen = sizeof dat;
		jd.buf = dat;
		flags = 0;
		if ((r = getmsg(fd, &jc, &jd, &flags)) < 0)
			break;
	}
	return len;
}

/* refuse indication seq: tcp drops the connection (sockmod keeps the
   T_OK_ACK of a T_DISCON_REQ to itself; a T_ERROR_ACK is a stray later) */
static __inline__ void
amix_net_refuse(int s, long seq)
{
	long req[2];
	struct strbuf c;

	req[0] = AMIX_NET_T_DISCON_REQ;
	req[1] = seq;
	c.maxlen = c.len = sizeof req;
	c.buf = (char *)req;
	(void)putmsg(s, &c, (struct strbuf *)0, RS_HIPRI);
}

static __inline__ int
amix_net_done(struct amix_net_pend *p, struct sockaddr *addr, int *addrlen)
{
	int afd = p->afd;

	if (addr != 0 && addrlen != 0) {
		int n = p->srclen < *addrlen ? p->srclen : *addrlen;

		if (n > 0)
			memcpy(addr, p->src, n);
		*addrlen = p->srclen;
	}
	p->lfd = -1;
	return afd;
}

/* wait up to ms for the ack of p's T_CONN_RES on listener s: 1 (accepted:
   p->afd), 0 (still pending), -1 (refused or failed, errno; p freed) */
static __inline__ int
amix_net_wait_ack(int s, struct amix_net_pend *p, long ms)
{
	long ctl[64], left = ms;
	struct pollfd pf;
	struct sockaddr_in peer;
	int n, sl, plen;

	/* in slices of 100 ms: they count the time (AMIX's libc has no
	   gettimeofday), to 100 ms */
	for (;;) {
		sl = left < 100 ? (int)left : 100;
		pf.fd = s;
		pf.events = POLLPRI;
		pf.revents = 0;
		if ((n = poll(&pf, 1, sl)) < 0 && errno != EINTR)
			break;
		if (n <= 0) {		/* a signal costs its slice too */
			left -= sl;
			p->ms += sl;
		}
		if (pf.revents & POLLPRI) {
			n = amix_net_get_hipri(s, ctl, sizeof ctl);
			if (n < 0)
				break;
			if (n >= 2 * (int)sizeof(long) && ctl[0] == AMIX_NET_T_OK_ACK &&
			    ctl[1] == AMIX_NET_T_CONN_RES) {
				if (p->ms >= 1000)
					AMIX_ACCEPT_EVENT(s, "late", p->ms);
				return 1;
			}
			if (n >= 3 * (int)sizeof(long) && ctl[0] == AMIX_NET_T_ERROR_ACK &&
			    ctl[1] == AMIX_NET_T_CONN_RES) {
				(void)close(p->afd);	/* tcp has answered: nothing points at it */
				p->lfd = -1;
				if (ctl[2] == AMIX_NET_TSYSERR && n >= 4 * (int)sizeof(long) && ctl[3] > 0)
					errno = (int)ctl[3];
				else
					errno = ECONNABORTED;	/* TBADSEQ: the client went away */
				return -1;
			}
			if (n > 0)
				AMIX_ACCEPT_EVENT(s, "stray", n);
			continue;
		}
		if (left <= 0)
			break;
	}
	/* sockmod marks the acceptor connected when the T_OK_ACK passes it: if
	   it is, the ack was lost on the way up (a second M_PCPROTO is freed
	   at the stream head), and the connection is the acceptor's */
	plen = sizeof peer;
	if (getpeername(p->afd, (struct sockaddr *)&peer, &plen) == 0) {
		AMIX_ACCEPT_EVENT(s, "lost", p->ms);
		return 1;
	}
	return 0;
}

/* the first normal message at s's stream head, peeked into ctl (an
   I_PEEK: the stream head only, nothing goes to sockmod); its control
   length, 0: none */
static __inline__ int
amix_net_peek(int s, long *ctl, int max)
{
	char dat[16];
	struct strpeek pk;

	memset(ctl, 0, max);
	pk.ctlbuf.maxlen = max - (int)sizeof(long);
	pk.ctlbuf.len = 0;
	pk.ctlbuf.buf = (char *)ctl;
	pk.databuf.maxlen = sizeof dat;
	pk.databuf.len = 0;
	pk.databuf.buf = dat;
	pk.flags = 0;
	if (ioctl(s, I_PEEK, &pk) <= 0)
		return 0;
	return pk.ctlbuf.len > 0 ? pk.ctlbuf.len : 0;
}

/* is ctl (len bytes) a whole T_CONN_IND? */
static __inline__ int
amix_net_conn_ind(long *ctl, int len)
{
	return len >= 6 * (int)sizeof(long) && ctl[0] == AMIX_NET_T_CONN_IND &&
	       ctl[1] >= 0 && ctl[2] >= 0 && ctl[1] + ctl[2] <= len;
}

/* amix_accept() on an AF_INET listener s, O_NONBLOCK now; blocking: the
   caller's listener blocks.  -2: not AF_INET, libsocket's accept() */
static __inline__ int
amix_net_accept(int s, struct sockaddr *addr, int *addrlen, int blocking)
{
	long ctl[64];
	struct amix_net_pend *p, *t;
	struct pollfd pf;
	struct strbuf c;
	struct strfdinsert fi;
	struct sockaddr_in any;
	long res[5], seq;
	int i, r, n, flags, e;

	/* a handshake still waiting for its ack comes first, and alone */
	if ((p = amix_net_pend_find(s)) != 0) {
		r = amix_net_wait_ack(s, p, 0);
		if (r > 0)
			return amix_net_done(p, addr, addrlen);
		if (r < 0)
			return -1;
		errno = blocking ? ECONNABORTED : EAGAIN;	/* "noack" was said */
		return -1;
	}
	for (;;) {
		/* a blocking listener waits here (and only here) for a connection */
		pf.fd = s;
		pf.events = POLLRDNORM | POLLPRI;
		pf.revents = 0;
		if (poll(&pf, 1, blocking ? -1 : 0) < 0)
			return -1;
		/* no handshake waits for an ack: a high-priority message is a stray */
		for (i = 0; (pf.revents & POLLPRI) && i < 8; i++) {
			if ((r = amix_net_get_hipri(s, ctl, sizeof ctl)) < 0)
				return -1;
			if (r > 0)
				AMIX_ACCEPT_EVENT(s, "stray", r);
			pf.revents = 0;
			if (poll(&pf, 1, 0) < 0)
				return -1;
		}
		if ((pf.revents & POLLRDNORM) && !(pf.revents & POLLPRI))
			break;
		if (!blocking) {
			errno = EAGAIN;
			return -1;
		}
	}
	n = amix_net_peek(s, ctl, sizeof ctl);
	if (amix_net_conn_ind(ctl, n) && ctl[1] >= (long)sizeof(short) &&
	    *(short *)((char *)ctl + ctl[2]) != AF_INET)
		return -2;
	memset(ctl, 0, sizeof ctl);
	c.maxlen = sizeof ctl - sizeof(long);
	c.len = 0;
	c.buf = (char *)ctl;
	flags = 0;
	if ((r = getmsg(s, &c, (struct strbuf *)0, &flags)) < 0)
		return -1;	/* EAGAIN, or the stream's error (M_ERROR) */
	while (r & (MORECTL | MOREDATA)) {	/* never for tcp: drop the rest */
		long junk[32];
		char dat[64];
		struct strbuf jc, jd;

		jc.maxlen = sizeof junk;
		jc.buf = (char *)junk;
		jd.maxlen = sizeof dat;
		jd.buf = dat;
		flags = 0;
		if ((r = getmsg(s, &jc, &jd, &flags)) < 0)
			break;
		c.len = 0;
	}
	if (!amix_net_conn_ind(ctl, c.len)) {
		/* T_DISCON_IND: the indication went away before it was taken */
		if (c.len >= (int)sizeof(long) && ctl[0] != AMIX_NET_T_DISCON_IND)
			AMIX_ACCEPT_EVENT(s, "other", ctl[0]);
		errno = ECONNABORTED;
		return -1;
	}
	seq = ctl[5];
	t = amix_net_pend_tab();
	for (p = 0, i = 0; i < AMIX_ACCEPT_MAXPEND; i++)
		if (t[i].lfd == -1) {
			p = &t[i];	/* amix_accept() made sure there is one */
			break;
		}
	p->srclen = ctl[1] < (long)sizeof p->src ? (int)ctl[1] : (int)sizeof p->src;
	memcpy(p->src, (char *)ctl + ctl[2], p->srclen);
	p->ms = 0;
	/* the acceptor: tcp wants it bound (TS_IDLE) */
	memset(&any, 0, sizeof any);
	any.sin_family = AF_INET;
	if ((p->afd = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
		e = errno;
		amix_net_refuse(s, seq);
		AMIX_ACCEPT_EVENT(s, "refused", e);
		errno = e;
		return -1;
	}
	if (bind(p->afd, (struct sockaddr *)&any, sizeof any) < 0)
		goto refuse;
	res[0] = AMIX_NET_T_CONN_RES;
	res[1] = 0;		/* ACCEPTOR_id: I_FDINSERT puts the queue there */
	res[2] = 0;		/* OPT_length */
	res[3] = 0;		/* OPT_offset */
	res[4] = seq;
	fi.ctlbuf.maxlen = fi.ctlbuf.len = sizeof res;
	fi.ctlbuf.buf = (char *)res;
	fi.databuf.maxlen = 0;
	fi.databuf.len = -1;
	fi.databuf.buf = 0;
	fi.flags = 0;
	fi.fildes = p->afd;
	fi.offset = sizeof(long);
	if (ioctl(s, I_FDINSERT, &fi) < 0)
		goto refuse;	/* nothing went down: the acceptor can go */
	p->lfd = s;
	r = amix_net_wait_ack(s, p, AMIX_ACCEPT_ACK_MS);
	if (r > 0)
		return amix_net_done(p, addr, addrlen);
	if (r < 0)
		return -1;
	AMIX_ACCEPT_EVENT(s, "noack", p->ms);
	errno = blocking ? ECONNABORTED : EAGAIN;
	return -1;
refuse:
	e = errno;
	(void)close(p->afd);
	amix_net_refuse(s, seq);
	AMIX_ACCEPT_EVENT(s, "refused", e);
	errno = e;
	return -1;
}

static __inline__ int
amix_accept(int s, struct sockaddr *addr, int *addrlen)
{
	int fl, r, e, blocking, i;
	struct amix_net_pend *t;

	if ((fl = fcntl(s, F_GETFL, 0)) < 0)
		return -1;
	/* a free slot for a handshake that may stay pending */
	if (!amix_accept_pending(s)) {
		t = amix_net_pend_tab();
		for (i = 0; i < AMIX_ACCEPT_MAXPEND && t[i].lfd != -1; i++)
			;
		if (i == AMIX_ACCEPT_MAXPEND) {
			errno = EMFILE;
			return -1;
		}
	}
	blocking = !(fl & (O_NONBLOCK | O_NDELAY));
	if (blocking && fcntl(s, F_SETFL, fl | O_NONBLOCK) < 0)
		return -1;
	r = amix_net_accept(s, addr, addrlen, blocking);
	e = errno;
	if (blocking)
		(void)fcntl(s, F_SETFL, fl);
	errno = e;
	if (r == -2)		/* not AF_INET: libsocket's, as the caller has it */
		return accept(s, addr, addrlen);
	return r;
}

#endif /* AMIX_NET_H */
