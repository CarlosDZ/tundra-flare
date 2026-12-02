#ifndef FLARE_POLICY_H
#define FLARE_POLICY_H

#include <stddef.h>

#define POLICY_COLORS 8
#define POLICY_NAME_MAX 32
#define POLICY_PROGRAMS 32
#define POLICY_PATH_MAX 256
#define POLICY_ATTENDED (-1)
#define POLICY_WEIGHT_MAX 255

struct rule {
	int pass;
	char colors[POLICY_COLORS][POLICY_NAME_MAX];
	int ncolors;
	char fallback[POLICY_NAME_MAX];
	int life;
	int options;
	int wmin, wmax;
	int critical;
	int locked;
};

struct program_rule {
	char exe[POLICY_PATH_MAX];
	struct rule rule;
};

struct policy {
	struct rule dbus, networkd, blueice;
	struct program_rule program[POLICY_PROGRAMS];
	int nprograms;
};

int policy_parse(const char *text, size_t len, struct policy *p, char *err,
                 size_t errlen);
void policy_default(struct policy *p);
const struct rule *policy_daemon(const struct policy *p, const char *name);
void policy_program(const struct policy *p, const char *exe, struct rule *out);
const char *policy_color(const struct rule *r, const char *wanted);

#endif
