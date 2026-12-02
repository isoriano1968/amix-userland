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

/* a high-priority message on a listener that nobody waited for: what wedged
   sshd before amix_accept (library/amixc99's amix_net.h); must not happen */
#define AMIX_ACCEPT_STRAY(fd, len) \
	syslog(LOG_ERR, "amix_accept: stray high-priority message (%d bytes) on fd %d", (int)(len), (fd))
#include <amix_net.h>

/* sshd's listener is O_NONBLOCK (sshd.c set_nonblock): libsocket's accept()
   then can fail with EAGAIN after sending T_CONN_RES, leave the client on a
   leaked acceptor stream and the late T_OK_ACK at the listener's stream
   head, where it hides every later connection from select(): TCP connects,
   no banner, until sshd is restarted.  amix_accept() keeps the handshake
   blocking */
int
amix_ssh_accept(int s, struct sockaddr *a, int *n)
{
	return amix_accept(s, a, n);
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
