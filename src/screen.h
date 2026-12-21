#ifndef FLARE_SCREEN_H
#define FLARE_SCREEN_H

#include "state.h"

int screen_open(struct state *st, void (*apply)(const struct acts *), int fd);
int screen_fd(void);
int screen_prepare(void);
int screen_dispatch(int readable);
void screen_update(void);
int screen_wait_ms(void);
void screen_tick(void);
void screen_close(void);

#endif
