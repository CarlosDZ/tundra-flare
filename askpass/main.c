#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "cli.h"
#include "wire.h"

#define ASKS_NAME "tundra-flare.socket"

static char buf[WIRE_MAX];

static int path_of(char *out, size_t size) {
#ifdef FLARE_TEST
	const char *t = getenv("FLARE_ASKPASS");
	if (t)
		return snprintf(out, size, "%s", t) < (int)size ? 0 : -1;
#endif
	return snprintf(out, size, "/run/user/%u/%s", (unsigned)getuid(),
	                ASKS_NAME) < (int)size
	           ? 0
	           : -1;
}

static void cut(char *s, size_t max) {
	size_t n = strlen(s);
	if (n <= max)
		return;
	while (max && ((unsigned char)s[max] & 0xc0) == 0x80)
		max--;
	s[max] = '\0';
}

static int put(int fd, const char *s, size_t n) {
	while (n) {
		ssize_t k = write(fd, s, n);
		if (k < 0 && errno == EINTR)
			continue;
		if (k <= 0)
			return -1;
		s += k;
		n -= (size_t)k;
	}
	return 0;
}

static int ask(char *prompt) {
	struct sockaddr_un a = {.sun_family = AF_UNIX};
	const char *hint = getenv("SSH_ASKPASS_PROMPT"), *secret;
	size_t n;
	if (!wire_hint_ok(hint))
		hint = NULL;
	if (path_of(a.sun_path, sizeof(a.sun_path)) < 0) {
		fprintf(stderr, "tundra-askpass: the path of flare is too long\n");
		return 1;
	}
	cut(prompt, WIRE_PROMPT_MAX);
	int len = wire_ask_encode(hint, prompt, buf, sizeof(buf));
	int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
	if (fd < 0 || len < 0) {
		perror("tundra-askpass: socket error");
		return 1;
	}
	if (connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0) {
		perror("tundra-askpass: connect error");
		close(fd);
		return 1;
	}
	if (send(fd, buf, (size_t)len, MSG_NOSIGNAL) != len) {
		perror("tundra-askpass: send error");
		close(fd);
		return 1;
	}
	ssize_t k;
	while ((k = recv(fd, buf, sizeof(buf), 0)) < 0 && errno == EINTR)
		;
	close(fd);
	int r = k > 0 ? wire_reply_decode(buf, (size_t)k, &secret, &n) : -1;
	if (r < 0)
		fprintf(stderr, "tundra-askpass: flare gave no answer\n");
	if (r == 1 && (put(1, secret, n) < 0 || put(1, "\n", 1) < 0))
		r = -1;
	explicit_bzero(buf, sizeof(buf));
	return r == 1 ? 0 : 1;
}

int main(int argc, char **argv) {
	switch (cli_askpass(argc, argv)) {
	case CLI_VERSION:
		printf("tundra-askpass %s\n", TUNDRA_FLARE_VERSION);
		return 0;
	case CLI_HELP:
		cli_askpass_usage(stdout);
		return 0;
	case CLI_RUN:
		return ask(argv[1]);
	default:
		cli_askpass_usage(stderr);
		return 2;
	}
}
