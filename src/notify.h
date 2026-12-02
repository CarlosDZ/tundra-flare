#ifndef FLARE_NOTIFY_H
#define FLARE_NOTIFY_H

#include "state.h"

struct notify;

struct notify *notify_open(struct state *st, void (*changed)(void *),
                           void *data);
void notify_free(struct notify *n);
int notify_fd(struct notify *n);
int notify_wait_ms(struct notify *n);
void notify_process(struct notify *n);
void notify_emit(struct notify *n, const struct act *a);

#endif
