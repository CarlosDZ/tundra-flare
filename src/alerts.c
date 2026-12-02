#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tundra/blueice.h>

#include "alerts.h"

static int id_of(const char *s, unsigned *id, const char **rest) {
	char *end;
	unsigned long v = strtoul(s, &end, 10);
	if (end == s || *end != ' ' || v == 0 || v > 0xffffffffUL)
		return -1;
	*id = (unsigned)v;
	*rest = end + 1;
	return 0;
}

static void split(const char *list, struct alert_msg *m) {
	const char *p = list;
	m->noptions = 0;
	while (*p && m->noptions < ALERT_OPTIONS) {
		size_t n = strcspn(p, ",");
		if (n && n <= ALERT_TOKEN) {
			memcpy(m->option[m->noptions], p, n);
			m->option[m->noptions++][n] = '\0';
		}
		p += n;
		if (*p == ',')
			p++;
	}
}

int alerts_line(const char *line, struct alert_msg *m) {
	struct blueice_parsed b;
	const char *rest;
	memset(m, 0, sizeof(*m));
	if (!strncmp(line, "event alert-closed ", 19)) {
		char *end;
		unsigned long v = strtoul(line + 19, &end, 10);
		if (end == line + 19 || (*end && *end != ' ') || !v || v > 0xffffffffUL)
			return -1;
		m->id = (unsigned)v;
		m->kind = ALERT_CLOSED;
		return 0;
	}
	if (strncmp(line, "ALERT ", 6) || id_of(line + 6, &m->id, &rest) < 0)
		return -1;
	const char *alert = strchr(rest, ' ');
	if (!alert || strncmp(alert + 1, "alert ", 6) ||
	    blueice_alert_parse(alert + 1, &b) < 0)
		return -1;
	m->kind = ALERT_NEW;
	m->level = b.level;
	snprintf(m->by, sizeof(m->by), "%s", b.by);
	snprintf(m->on, sizeof(m->on), "%s", b.on);
	snprintf(m->kase, sizeof(m->kase), "%s", b.kase);
	split(b.reply, m);
	const char *text = strstr(alert, " -- ");
	if (text)
		snprintf(m->text, sizeof(m->text), "%s", text + 4);
	return 0;
}
