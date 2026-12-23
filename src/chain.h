#ifndef FLARE_CHAIN_H
#define FLARE_CHAIN_H

#include <stddef.h>
#include <sys/types.h>

#include "field.h"
#include "peer.h"
#include "wire.h"

#define CHAIN_MAX 16
#define CHAIN_CMDLINE 2048
#define ASK_TEXT 512
#define ASK_DETAIL 160
#define ASK_TRIES 3
#define ASK_TRIES_MAX 99
#define ASK_COOLBOX "coolbox"

struct link {
	pid_t pid, ppid;
	unsigned long long start;
	uid_t uid[PEER_UIDS];
	char comm[PEER_NAME_MAX];
	char cmdline[CHAIN_CMDLINE];
	size_t cmdlen;
	int cmdcut;
};

struct chain {
	uid_t self;
	int askpass, coolbox;
	int n;
	struct link l[CHAIN_MAX];
};

enum ask_kind {
	ASK_ROOT,
	ASK_KEY,
	ASK_PASSWORD,
	ASK_PIN,
	ASK_HOST,
	ASK_DECLARED,
	ASK_BRANCH,
	ASK_BRANCH_PIN,
	ASK_RECOVERY,
	ASK_USB
};

enum ask_answer { ANSWER_FIELD, ANSWER_OPTIONS, ANSWER_NONE, ANSWER_WAIT };

struct ask {
	enum ask_kind kind;
	enum ask_answer answer;
	enum field_input input;
	char what[ASK_TEXT];
	char detail[ASK_DETAIL];
	char who[PEER_NAME_MAX];
	char order[ASK_TEXT];
	pid_t asker;
	unsigned long long asker_start;
	pid_t pids[CHAIN_MAX];
	int npids;
	int attempt, attempts;
	unsigned marks;
};

int chain_stat(const char *text, struct link *l);
int chain_join(const char *args, size_t len, int cut, char *out, size_t size);
int chain_sudo(const char *args, size_t len, int cut, char *user, size_t usize,
               char *order, size_t osize);
int chain_ssh(const char *prompt, struct ask *a);
int chain_coolbox(const struct wire_ask *w, struct ask *a);
int chain_ask(const struct chain *c, const struct wire_ask *w, struct ask *a);
const char *chain_kind(enum ask_kind k);

#endif
