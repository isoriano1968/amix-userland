/* accepttest.c -- a select()-driven TCP server with an O_NONBLOCK listener,
 * as sshd is, for amix_net.h's amix_accept() against libsocket's accept().
 *
 *   accepttest PORT [SECONDS]
 * built twice by "make test": accepttest-old calls accept(), accepttest-new
 * amix_accept().  Every connection it accepts gets "OK <n>\n" and is closed.
 * Each 5 s, and at the end (SECONDS, default 600, or SIGINT/SIGTERM), one
 * line on stdout:
 *   t=<s> accepted=<n> eagain=<n> err=<n> strays=<n> fds=<n> idle=<s>
 * eagain: accept() failed with EAGAIN although select() had called the
 * listener readable (libsocket's lost ack); strays: high-priority messages
 * amix_accept() took off the listener; fds: open descriptors (a leaked
 * acceptor stream adds one each); idle: seconds since select() last reported
 * the listener readable.  A wedged listener shows idle growing while the
 * client on the PC (acceptload.py) sees connections without "OK".
 * Exit status 0 if no accept failed with an error other than EAGAIN.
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

static unsigned long strays;
#define AMIX_ACCEPT_STRAY(fd, len) (strays++)
#include "amix_net.h"

extern int socket(), bind(), listen(), setsockopt(), select();

#ifdef USE_AMIX_ACCEPT
#define ACCEPT amix_accept
#define WHICH "amix_accept"
#else
#define ACCEPT accept
#define WHICH "accept"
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
	unsigned long accepted = 0, eagain = 0, err = 0;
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
		if (n > 0 && FD_ISSET(s, &r)) {
			int first = 1;

			lastread = now;
			for (;;) {
				struct sockaddr_in from;
				int len = sizeof from, c;
				char msg[32];

				c = ACCEPT(s, (struct sockaddr *)&from, &len);
				if (c < 0) {
					if (errno == EAGAIN || errno == EWOULDBLOCK) {
						eagain += first;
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
			printf("t=%ld accepted=%lu eagain=%lu err=%lu strays=%lu fds=%d idle=%ld\n",
			       (long)(now - t0), accepted, eagain, err, strays, open_fds(), (long)(now - lastread));
			fflush(stdout);
			last = now;
		}
	}
	printf("end t=%ld accepted=%lu eagain=%lu err=%lu strays=%lu fds=%d idle=%ld\n",
	       (long)(time(NULL) - t0), accepted, eagain, err, strays, open_fds(), (long)(time(NULL) - lastread));
	return err != 0;
}
