#ifndef FLARE_PROC_H
#define FLARE_PROC_H

#include <stddef.h>
#include <sys/types.h>

#include "chain.h"
#include "peer.h"

int proc_slurp(int dir, const char *name, char *buf, size_t size);
int proc_dir(pid_t pid);
int proc_status(int dir, struct peer_proc *p);
pid_t proc_pid_of(int pidfd);
int proc_exe(int dir, char *buf, size_t size);
int proc_alive(int pidfd);
int proc_chain(int pidfd, const char *askpass, const char *coolbox,
               struct chain *c);

#endif
