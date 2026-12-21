#include "cli.c"
#include "test.h"

static int count(char **argv) {
	int n = 0;
	while (argv[n])
		n++;
	return n;
}

static enum cli_mode parse(char **argv) { return cli_parse(count(argv), argv); }

int main(void) {
	char *none[] = {"tundra-flare", NULL};
	char *version[] = {"tundra-flare", "--version", NULL};
	char *help[] = {"tundra-flare", "-h", NULL};
	char *extra[] = {"tundra-flare", "now", NULL};
	CHECK(parse(none) == CLI_RUN, "it runs without arguments");
	CHECK(parse(version) == CLI_VERSION && parse(help) == CLI_HELP,
	      "--version and -h");
	CHECK(parse(extra) == CLI_USAGE, "anything else is a usage error");
	char *asked[] = {"tundra-askpass", "[sudo] password for u: ", NULL};
	char *bare[] = {"tundra-askpass", NULL};
	char *two[] = {"tundra-askpass", "a", "b", NULL};
	char *aversion[] = {"tundra-askpass", "--version", NULL};
	CHECK(cli_askpass(count(asked), asked) == CLI_RUN,
	      "tundra-askpass runs with what it asks for");
	CHECK(cli_askpass(count(aversion), aversion) == CLI_VERSION,
	      "and has --version");
	CHECK(cli_askpass(count(bare), bare) == CLI_USAGE &&
	          cli_askpass(count(two), two) == CLI_USAGE,
	      "and needs one argument");
	return test_summary();
}
