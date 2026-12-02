#include <stdio.h>

#include "cli.h"

int main(int argc, char **argv) {
	switch (cli_parse(argc, argv)) {
	case CLI_VERSION:
		printf("tundra-flare %s\n", TUNDRA_FLARE_VERSION);
		return 0;
	case CLI_HELP:
		cli_usage(stdout);
		return 0;
	case CLI_RUN:
		fprintf(stderr, "tundra-flare: nothing to show yet\n");
		return 1;
	default:
		cli_usage(stderr);
		return 2;
	}
}
