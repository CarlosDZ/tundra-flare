#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tundra/conf.h>

#include "policy.h"

static void rule_default(struct rule *r, int daemon) {
	memset(r, 0, sizeof(*r));
	r->pass = 1;
	snprintf(r->colors[0], POLICY_NAME_MAX, "%s", daemon ? "warn" : "accent");
	r->ncolors = 1;
	snprintf(r->fallback, POLICY_NAME_MAX, "%s", r->colors[0]);
	r->life = daemon ? POLICY_ATTENDED : 10;
	r->options = 1;
	r->wmin = 0;
	r->wmax = daemon ? 140 : 100;
	r->critical = r->wmax;
	r->locked = daemon;
}

void policy_default(struct policy *p) {
	memset(p, 0, sizeof(*p));
	rule_default(&p->dbus, 0);
	rule_default(&p->networkd, 1);
	rule_default(&p->blueice, 1);
	p->blueice.wmax = p->blueice.critical = POLICY_WEIGHT_MAX;
}

static int name_ok(const char *s) {
	size_t n = strlen(s);
	if (!n || n >= POLICY_NAME_MAX)
		return 0;
	for (size_t i = 0; i < n; i++)
		if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') ||
		      s[i] == '_' || s[i] == '.' || s[i] == '-'))
			return 0;
	return 1;
}

static int yes_no(const char *v, int *out) {
	if (!strcmp(v, "yes"))
		*out = 1;
	else if (!strcmp(v, "no"))
		*out = 0;
	else
		return -1;
	return 0;
}

static int number(const char *s, int max, int *out) {
	char *end;
	long v = strtol(s, &end, 10);
	if (end == s || (*end && *end != ' ') || v < 0 || v > max)
		return -1;
	*out = (int)v;
	return 0;
}

static int colors(const char *v, struct rule *r) {
	char buf[TCONF_VALUE_MAX], *save = NULL;
	snprintf(buf, sizeof(buf), "%s", v);
	r->ncolors = 0;
	for (char *w = strtok_r(buf, " \t", &save); w;
	     w = strtok_r(NULL, " \t", &save)) {
		if (r->ncolors == POLICY_COLORS || !name_ok(w))
			return -1;
		snprintf(r->colors[r->ncolors++], POLICY_NAME_MAX, "%s", w);
	}
	return r->ncolors ? 0 : -1;
}

static int item(const struct tconf_item *it, struct rule *r, char *exe) {
	const char *k = it->key, *v = it->value;
	if (!strcmp(k, "pass"))
		return yes_no(v, &r->pass);
	if (!strcmp(k, "options"))
		return yes_no(v, &r->options);
	if (!strcmp(k, "colors"))
		return colors(v, r);
	if (!strcmp(k, "fallback") && name_ok(v)) {
		snprintf(r->fallback, POLICY_NAME_MAX, "%s", v);
		return 0;
	}
	if (!strcmp(k, "life")) {
		if (!strcmp(v, "attended")) {
			r->life = POLICY_ATTENDED;
			return 0;
		}
		return number(v, 86400, &r->life) || !r->life ? -1 : 0;
	}
	if (!strcmp(k, "weight")) {
		const char *sp = strchr(v, ' ');
		return !sp || number(v, POLICY_WEIGHT_MAX, &r->wmin) ||
		               number(sp + 1, POLICY_WEIGHT_MAX, &r->wmax) ||
		               r->wmin > r->wmax
		           ? -1
		           : 0;
	}
	if (!strcmp(k, "critical"))
		return number(v, POLICY_WEIGHT_MAX, &r->critical);
	if (!strcmp(k, "locked")) {
		if (!strcmp(v, "show"))
			r->locked = 1;
		else if (!strcmp(v, "hide"))
			r->locked = 0;
		else
			return -1;
		return 0;
	}
	if (!strcmp(k, "exe") && exe && v[0] == '/' && it->len < POLICY_PATH_MAX) {
		memcpy(exe, v, it->len + 1);
		return 0;
	}
	return -1;
}

static int fail(char *err, size_t n, int line, const char *what,
                const char *key) {
	snprintf(err, n, "line %d: %s%s%s", line, what, *key ? " " : "", key);
	return -1;
}

static int in(const struct rule *r, const char *color) {
	for (int i = 0; i < r->ncolors; i++)
		if (!strcmp(r->colors[i], color))
			return 1;
	return 0;
}

int policy_parse(const char *text, size_t len, struct policy *p, char *err,
                 size_t errlen) {
	static struct tconf g;
	struct rule *of[TCONF_BLOCKS_MAX];
	char *exe[TCONF_BLOCKS_MAX];
	int line[POLICY_PROGRAMS];
	int seen[3] = {0};
	policy_default(p);
	if (tconf_parse(text, len, &g) < 0)
		return fail(err, errlen, g.err_line, g.err, "");
	for (int b = 0; b < g.nblocks; b++) {
		const char *name = g.blocks[b].name;
		int k = !strcmp(name, "dbus")       ? 0
		        : !strcmp(name, "networkd") ? 1
		        : !strcmp(name, "blueice")  ? 2
		                                    : -1;
		exe[b] = NULL;
		if (k >= 0) {
			if (seen[k]++)
				return fail(err, errlen, g.blocks[b].line, "twice", name);
			of[b] = k == 0 ? &p->dbus : k == 1 ? &p->networkd : &p->blueice;
		} else if (!strcmp(name, "program")) {
			if (p->nprograms == POLICY_PROGRAMS)
				return fail(err, errlen, g.blocks[b].line, "too many", name);
			line[p->nprograms] = g.blocks[b].line;
			struct program_rule *pr = &p->program[p->nprograms++];
			pr->rule = (struct rule){.pass = 1,
			                         .life = POLICY_ATTENDED,
			                         .options = 1,
			                         .wmax = POLICY_WEIGHT_MAX,
			                         .critical = POLICY_WEIGHT_MAX,
			                         .locked = 1};
			of[b] = &pr->rule;
			exe[b] = pr->exe;
		} else {
			return fail(err, errlen, g.blocks[b].line, "unknown origin", name);
		}
	}
	for (int i = 0; i < g.n; i++) {
		const struct tconf_item *it = &g.items[i];
		if (it->block < 0)
			return fail(err, errlen, it->line, "outside a block", it->key);
		if (item(it, of[it->block], exe[it->block]) < 0)
			return fail(err, errlen, it->line, "bad", it->key);
	}
	for (int i = 0; i < p->nprograms; i++) {
		if (!p->program[i].exe[0])
			return fail(err, errlen, line[i], "a program without", "exe");
	}
	struct rule *all[3] = {&p->dbus, &p->networkd, &p->blueice};
	for (int i = 0; i < 3; i++)
		if (!in(all[i], all[i]->fallback))
			snprintf(all[i]->fallback, POLICY_NAME_MAX, "%s",
			         all[i]->colors[0]);
	return 0;
}

const struct rule *policy_daemon(const struct policy *p, const char *name) {
	if (!strcmp(name, "networkd"))
		return &p->networkd;
	if (!strcmp(name, "blueice"))
		return &p->blueice;
	return NULL;
}

static int min_life(int a, int b) {
	if (a == POLICY_ATTENDED)
		return b;
	if (b == POLICY_ATTENDED)
		return a;
	return a < b ? a : b;
}

void policy_program(const struct policy *p, const char *exe, struct rule *out) {
	const struct rule *g = &p->dbus, *r = NULL;
	*out = *g;
	for (int i = 0; exe && i < p->nprograms; i++)
		if (!strcmp(p->program[i].exe, exe))
			r = &p->program[i].rule;
	if (!r)
		return;
	out->pass = g->pass && r->pass;
	out->options = g->options && r->options;
	out->locked = g->locked && r->locked;
	out->life = min_life(g->life, r->life);
	out->wmin = r->wmin > g->wmin ? r->wmin : g->wmin;
	out->wmax = r->wmax < g->wmax ? r->wmax : g->wmax;
	if (out->wmin > out->wmax)
		out->wmin = out->wmax;
	out->critical = r->critical < out->wmax ? r->critical : out->wmax;
	if (out->critical < out->wmin)
		out->critical = out->wmin;
	if (!r->ncolors)
		return;
	out->ncolors = 0;
	for (int i = 0; i < r->ncolors; i++)
		if (in(g, r->colors[i]))
			memcpy(out->colors[out->ncolors++], r->colors[i], POLICY_NAME_MAX);
	if (!out->ncolors) {
		memcpy(out->colors[0], g->fallback, POLICY_NAME_MAX);
		out->ncolors = 1;
	}
	memcpy(out->fallback, in(out, r->fallback) ? r->fallback : out->colors[0],
	       POLICY_NAME_MAX);
}

const char *policy_color(const struct rule *r, const char *wanted) {
	return wanted && in(r, wanted) ? wanted : r->fallback;
}
