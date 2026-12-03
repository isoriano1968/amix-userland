/* amix-net.c -- AMIX differences: connect under way is EAGAIN, accept on a
   non-blocking listener, libgen dirname */
#include <errno.h>
#include <string.h>
#include <syslog.h>
#include <sys/types.h>
#include <sys/socket.h>
#undef connect
#undef accept

/* AMIX's <sys/socket.h> and <syslog.h> declare nothing */
extern int connect();
extern void syslog(int, const char *, ...);

/* what amix_accept (library/amixc99's amix_net.h) saw and should not
   have: a stray high-priority message on a listener, an ack late, lost or
   not there in AMIX_ACCEPT_ACK_MS (the handshake then stays pending), a
   connection refused for want of a descriptor */
#define AMIX_ACCEPT_EVENT(fd, what, n) \
	syslog(LOG_ERR, "amix_accept: %s (%ld) on listener fd %d", (what), (long)(n), (fd))
#include <amix_net.h>

/* sshd's listener is O_NONBLOCK (sshd.c set_nonblock): libsocket's accept()
   then can fail with EAGAIN after sending T_CONN_RES, leave the client on a
   leaked acceptor stream and the late T_OK_ACK at the listener's stream
   head, where it hides every later connection from select(): TCP connects,
   no banner, until sshd is restarted.  Blocking for the handshake (amixc99
   2.1) hung sshd in getmsg when the ack did not come (2026-12-03).
   amix_accept() does the handshake on the non-blocking listener and waits
   for the ack 5 s at most; every accept() of sshd comes here, so this file
   holds the pending handshakes */
int
amix_ssh_accept(int s, struct sockaddr *a, int *n)
{
	return amix_accept(s, a, n);
}

/* a handshake on listener s waits for its ack: sshd.c's accept loop
   (patches/0004) tries s again each second, readable or not */
int
amix_ssh_accept_pending(int s)
{
	return amix_accept_pending(s);
}

int
amix_connect(int s, const struct sockaddr *a, int n)
{
	int r = connect(s, a, n);

	if (r < 0 && errno == EAGAIN)
		errno = EINPROGRESS;
	return r;
}

/* libgen's dirname("/.ssh") is "", not "/": sshd then cannot check root's
   home and refuses every key.  POSIX's, in place */
char *
amix_dirname(char *p)
{
	char *e;

	if (p == NULL || *p == '\0')
		return ".";
	e = p + strlen(p) - 1;
	while (e > p && *e == '/')
		e--;
	while (e > p && *e != '/')
		e--;
	if (*e != '/')
		return ".";
	while (e > p && *e == '/')
		e--;
	e[1] = '\0';
	return p;
}
