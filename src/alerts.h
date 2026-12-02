#ifndef FLARE_ALERTS_H
#define FLARE_ALERTS_H

#include <stddef.h>

#define ALERT_OPTIONS 4
#define ALERT_TOKEN 64
#define ALERT_TEXT 256

enum alert_kind { ALERT_NONE, ALERT_NEW, ALERT_CLOSED };

struct alert_msg {
	enum alert_kind kind;
	unsigned id;
	int level;
	char by[ALERT_TOKEN + 1], on[ALERT_TOKEN + 1], kase[ALERT_TOKEN + 1];
	char text[ALERT_TEXT];
	char option[ALERT_OPTIONS][ALERT_TOKEN + 1];
	int noptions;
};

int alerts_line(const char *line, struct alert_msg *m);

#endif
