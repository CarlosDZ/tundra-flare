#include "chain.c"
#include "test.h"
#include "wire.c"

#define ME 1000

static struct chain c, b;
static struct ask a;

static void hop(const char *comm, uid_t ruid, uid_t euid, const char *args,
                size_t len) {
	struct link *l = &c.l[c.n];
	memset(l, 0, sizeof(*l));
	l->pid = 4000 + c.n;
	l->ppid = 4001 + c.n;
	l->start = 900 + (unsigned long long)c.n;
	l->uid[0] = ruid;
	l->uid[1] = l->uid[2] = euid;
	l->uid[3] = ruid;
	snprintf(l->comm, sizeof(l->comm), "%s", comm);
	memcpy(l->cmdline, args, len);
	l->cmdlen = len;
	c.n++;
}

#define LINK(comm, ruid, euid, args)                                           \
	hop(comm, ruid, euid, args, sizeof(args) - 1)

static void start(int askpass) {
	memset(&c, 0, sizeof(c));
	c.self = ME;
	c.askpass = askpass;
	if (askpass)
		LINK("tundra-askpass", ME, ME, "/usr/bin/tundra-askpass\0prompt");
}

static struct wire_ask wired(const char *hint, const char *prompt) {
	struct wire_ask w;
	memset(&w, 0, sizeof(w));
	snprintf(w.hint, sizeof(w.hint), "%s", hint);
	snprintf(w.prompt, sizeof(w.prompt), "%s", prompt);
	return w;
}

static int ask_for(const char *hint, const char *prompt,
                   const struct chain *behalf) {
	struct wire_ask w = wired(hint, prompt);
	return chain_ask(&c, behalf, &w, &a);
}

static int ask(const char *hint, const char *prompt) {
	return ask_for(hint, prompt, NULL);
}

static int sudo(const char *args, size_t len, const char *user,
                const char *order) {
	char u[64], o[ASK_TEXT];
	int r = chain_sudo(args, len, 0, u, sizeof(u), o, sizeof(o));
	if (r < 0)
		return !user;
	return user && !strcmp(u, user) && !strcmp(o, order);
}

#define JOIN(args, cut, out)                                                   \
	chain_join(args, sizeof(args) - 1, cut, out, sizeof(out))
#define SUDO(args, user, order) sudo(args, sizeof(args) - 1, user, order)

static void parsing(void) {
	struct link l;
	CHECK(chain_stat("812 (tundra-icegate) S 640 812 812 0 -1 4194560 1 0 0 0 "
	                 "2 3 0 0 20 0 1 0 5123 1000 200",
	                 &l) == 0 &&
	          l.pid == 812 && l.ppid == 640 && l.start == 5123 &&
	          !strcmp(l.comm, "tundra-icegate"),
	      "a stat gives the pid, name, parent and start");
	CHECK(chain_stat("9 (a) b) (c) R 1 9 9 0 -1 0 0 0 0 0 0 0 0 0 -2 -5 1 0 "
	                 "77 0",
	                 &l) == 0 &&
	          !strcmp(l.comm, "a) b) (c") && l.ppid == 1 && l.start == 77,
	      "with a name of spaces and brackets");
	CHECK(chain_stat("9 (x) S 1 9", &l) < 0 && chain_stat("9 x S 1", &l) < 0 &&
	          chain_stat("-9 (x) S 1 9 9 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 7 0",
	                     &l) < 0,
	      "a broken stat is refused");
	char out[64];
	CHECK(JOIN("ls\0-l\0my file\0it's\0$it's", 0, out) == 5 &&
	          !strcmp(out, "ls -l 'my file' \"it's\" '$it'\\''s'"),
	      "arguments joined as they would be typed");
	CHECK(JOIN("echo\0\0", 0, out) == 2 && !strcmp(out, "echo ''"),
	      "an empty argument shows");
	CHECK(JOIN("echo\0caf\xc3\xa9", 1, out) == 2 &&
	          !strcmp(out, "echo caf\xc3\xa9\xe2\x80\xa6"),
	      "a cut command line ends in an ellipsis");
	char small[12];
	JOIN("abcdefgh\0\xc3\xb1\xc3\xb1", 0, small);
	CHECK(!strcmp(small, "abcdefgh\xe2\x80\xa6"),
	      "and one too long, never inside a character");
}

static void sudo_args(void) {
	CHECK(SUDO("sudo\0-A\0icelink\0rule\0add\0allow\0tcp\0"
	           "22",
	           "root", "icelink rule add allow tcp 22"),
	      "sudo -A runs its command as root");
	CHECK(SUDO("sudo\0-A\0-u\0bob\0id", "bob", "id") &&
	          SUDO("sudo\0-Aubob\0id", "bob", "id") &&
	          SUDO("sudo\0--user=bob\0id", "bob", "id") &&
	          SUDO("sudo\0--us\0bob\0id", "bob", "id") &&
	          SUDO("sudo\0-Au\0#1001\0id", "#1001", "id"),
	      "or as the user it is given, however it is written");
	CHECK(SUDO("sudo\0-A\0-p\0x\0--\0-rm\0f", "root", "-rm f") &&
	          SUDO("sudo\0-A\0-g\0wheel\0id", "root", "id") &&
	          SUDO("sudo\0-A\0X=1\0env", "root", "X=1 env"),
	      "past its options, -- and their values");
	CHECK(SUDO("sudo\0-A\0-v", "root", "sudo -A -v") &&
	          SUDO("sudo\0-A\0-s", "root", "sudo -A -s"),
	      "with no command, the whole of it");
	CHECK(SUDO("sudo\0-A\0-e\0/etc/fstab", "root", "sudoedit /etc/fstab") &&
	          SUDO("sudoedit\0-A\0/etc/fstab", "root", "sudoedit /etc/fstab"),
	      "sudoedit, with its files");
	CHECK(SUDO("sudo\0-A\0-X\0id", NULL, NULL) &&
	          SUDO("sudo\0--pr\0x\0id", NULL, NULL) &&
	          SUDO("sudo\0-A\0-u", NULL, NULL) &&
	          SUDO("sudo\0--askpass=x\0id", NULL, NULL),
	      "an option it does not know is not guessed");
}

static const char host_new[] =
    "The authenticity of host 'localhost (::1)' can't be established.\n"
    "ED25519 key fingerprint is: "
    "SHA256:9kq3VxR2l0hb3hEJQf2qWx+0l5Zr8m2Cq8c7OaM1n4w\n"
    "This key is not known by any other names.\n"
    "Are you sure you want to continue connecting (yes/no/[fingerprint])? ";

static const char host_other[] =
    "The authenticity of host 'git.example (192.0.2.7)' can't be established\n"
    "but keys of different type are already known for this host.\n"
    "ECDSA key fingerprint is: SHA256:abc\n"
    "+---[ECDSA 256]---+\n"
    "|      .o.        |\n"
    "+----[SHA256]-----+\n"
    "This host key is known by the following other names/addresses:\n"
    "    ~/.ssh/known_hosts:3: git2.example\n"
    "Are you sure you want to continue connecting (yes/no/[fingerprint])? ";

static void ssh_text(void) {
	struct ask s;
	memset(&s, 0, sizeof(s));
	CHECK(chain_ssh("Enter passphrase for key '/home/u/.ssh/id_ed25519': ",
	                &s) == 0 &&
	          s.kind == ASK_KEY && s.answer == ANSWER_FIELD &&
	          !strcmp(s.what, "/home/u/.ssh/id_ed25519"),
	      "ssh names the key it opens");
	CHECK(chain_ssh(host_new, &s) == 0 && s.kind == ASK_HOST &&
	          s.answer == ANSWER_OPTIONS &&
	          !strcmp(s.what, "localhost (::1)") &&
	          !strcmp(s.detail, "ED25519 SHA256:9kq3VxR2l0hb3hEJQf2qWx+0l5Zr8m2"
	                            "Cq8c7OaM1n4w"),
	      "and a new server, with its fingerprint");
	CHECK(chain_ssh(host_other, &s) == 0 && s.kind == ASK_HOST &&
	          !strcmp(s.what, "git.example (192.0.2.7)") &&
	          !strcmp(s.detail, "ECDSA SHA256:abc"),
	      "with its art and other names too");
	CHECK(chain_ssh("u@git.example's password: ", &s) == 0 &&
	          s.kind == ASK_PASSWORD && !strcmp(s.what, "u@git.example"),
	      "the password of an account");
	CHECK(chain_ssh("Enter PIN for ECDSA-SK key /home/u/.ssh/id_sk: ", &s) ==
	              0 &&
	          s.kind == ASK_PIN && !strcmp(s.detail, "ECDSA-SK") &&
	          !strcmp(s.what, "/home/u/.ssh/id_sk"),
	      "the PIN of a security key");
	CHECK(chain_ssh("Enter passphrase for key '/a\nb': ", &s) < 0 &&
	          chain_ssh("The authenticity of host 'h (1)' can't be established."
	                    "\nED25519 key fingerprint is SHA256:x.\n"
	                    "Are you sure you want to continue connecting "
	                    "(yes/no/[fingerprint])? ",
	                    &s) < 0 &&
	          chain_ssh("Enter %.30s@%.128s's old password: ", &s) < 0 &&
	          chain_ssh("Allow use of key x?", &s) < 0,
	      "a text of another version, or another question, is not guessed");
}

static void cards(void) {
	start(1);
	LINK("sudo", ME, 0,
	     "sudo\0-A\0icelink\0rule\0add\0allow\0tcp\0"
	     "22");
	LINK("icelink", ME, ME, "icelink");
	LINK("hermit", ME, ME, "hermit");
	LINK("frost", ME, ME, "frost");
	CHECK(ask("", "[sudo] password for u: ") == 0 && a.kind == ASK_ROOT &&
	          a.answer == ANSWER_FIELD && !strcmp(a.what, "root") &&
	          !strcmp(a.who, "icelink") &&
	          !strcmp(a.order, "icelink rule add allow tcp 22") &&
	          a.attempts == 3 && a.asker == 4001 && a.asker_start == 901,
	      "sudo is confirming as root, asked by icelink, with its order");
	CHECK(a.npids == 5 && a.pids[0] == 4000 && a.pids[4] == 4004,
	      "and the whole chain, for the focus");
	CHECK(ask("none", "Sure? y/n") == 0 && a.kind == ASK_ROOT &&
	          a.answer == ANSWER_FIELD && !strcmp(a.what, "root"),
	      "whatever sudo says it asks");

	start(1);
	LINK("sudo", ME, ME, "sudo\0true");
	LINK("hermit", ME, ME, "hermit");
	CHECK(ask("", "[sudo] password for u: ") == 0 && a.kind == ASK_DECLARED &&
	          !strcmp(a.who, "sudo") &&
	          !strcmp(a.what, "[sudo] password for u:"),
	      "a sudo that is no setuid program only declares");

	start(1);
	LINK("ssh", ME, ME,
	     "ssh\0-o\0SendEnv=GIT_PROTOCOL\0git@localhost\0git-receive-pack "
	     "'/srv/r.git'");
	LINK("git", ME, ME, "git\0push");
	CHECK(ask("", "Enter passphrase for key '/home/u/.ssh/id_ed25519': ") ==
	              0 &&
	          a.kind == ASK_KEY && !strcmp(a.who, "git") &&
	          !strcmp(a.what, "/home/u/.ssh/id_ed25519") &&
	          !strcmp(a.order, "ssh -o SendEnv=GIT_PROTOCOL git@localhost "
	                           "\"git-receive-pack '/srv/r.git'\"") &&
	          a.attempts == 3,
	      "ssh asks the key it names, for git");
	CHECK(ask("", host_new) == 0 && a.kind == ASK_HOST &&
	          a.answer == ANSWER_OPTIONS && !a.attempts,
	      "and a new server, with options and no attempts");
	CHECK(ask("", "Please type 'yes', 'no' or the fingerprint: ") == 0 &&
	          a.kind == ASK_DECLARED && !strcmp(a.who, "ssh") &&
	          a.answer == ANSWER_FIELD,
	      "what it does not say like openssh 10.6 is declared by ssh");
	CHECK(ask("none", "Confirm user presence for key ED25519-SK SHA256:x") ==
	              0 &&
	          a.kind == ASK_DECLARED && a.answer == ANSWER_NONE,
	      "and a notice of ssh only informs");
	CHECK(ask("confirm", "Allow use of key /k?") == 0 &&
	          a.kind == ASK_DECLARED && a.answer == ANSWER_OPTIONS,
	      "and a confirmation has its options");

	start(1);
	LINK("hermit", ME, ME, "hermit");
	LINK("frost", ME, ME, "frost");
	CHECK(ask("", "the key of my store") == 0 && a.kind == ASK_DECLARED &&
	          !strcmp(a.who, "hermit") &&
	          !strcmp(a.what, "the key of my store") && !a.attempts,
	      "tundra-askpass run by hand is declared by who ran it");

	start(0);
	LINK("vault", ME, ME, "vault\0open");
	LINK("hermit", ME, ME, "hermit");
	CHECK(ask("", "the key of my store") == 0 && a.kind == ASK_DECLARED &&
	          !strcmp(a.who, "vault") && a.asker == 4000,
	      "and a program that is not tundra-askpass, by itself");

	start(1);
	LINK("sudo", ME, 0, "sudo\0printf\0a\x1b[2Jb");
	LINK("icelink", ME, ME, "icelink");
	CHECK(ask("", "x") == 0 && !strcmp(a.order, "printf 'a\\x1B[2Jb'") &&
	          a.marks == TSAFETEXT_CONTROL,
	      "an order with a control character comes escaped, and marked");
	start(1);
	LINK("sudo", ME, 0, "sudo\0rm\0/h\xd0\xbeme");
	LINK("ic\xe2\x80\xaeknil", ME, ME, "icelink");
	CHECK(ask("", "x") == 0 && !strcmp(a.order, "rm /h\xd0\xbeme") &&
	          !strcmp(a.who, "ic\\u{202E}knil") &&
	          a.marks == (TSAFETEXT_MIXED | TSAFETEXT_BIDI),
	      "a letter of another script marks it, and who asks is escaped too");
	start(1);
	LINK("vault", ME, ME, "vault");
	CHECK(ask("", "  the key\tof my store  ") == 0 &&
	          !strcmp(a.what, "  the key\\x09of my store"),
	      "what a program declares, without the spaces that end it");

	start(1);
	LINK("ssh", ME, ME, "ssh\0h");
	CHECK(ask("", "Enter passphrase for key '/k': ") == 0 &&
	          a.kind == ASK_KEY && !strcmp(a.who, "ssh"),
	      "with nobody above it, ssh itself asks");
	memset(&c, 0, sizeof(c));
	CHECK(ask("", "x") < 0, "and with no chain, nobody does");
}

static void behalf(void) {
	static const struct {
		const char *hint, *prompt;
		int ok;
		pid_t pid;
		const char *what, *desc;
	} rows[] = {
	    {"branch", "devel\n1 3\nfor 4242", 1, 4242, "devel",
	     "a last line says who coolbox asks for"},
	    {"branch", "devel\n1 3\nfor 4242\n", 1, 4242, "devel",
	     "with a new line at the end"},
	    {"pin", "crypto\n2 3\nfor 7", 1, 7, "crypto", "for a PIN too"},
	    {"recovery", "crypto\nfor 7", 1, 7, "crypto",
	     "and for a code, with no attempt"},
	    {"usb", "work\nfor 2147483647", 1, 2147483647, "work",
	     "or a USB, up to the largest pid"},
	    {"branch", "devel\nfor 7", 0, 0, NULL,
	     "it does not stand for the attempt"},
	    {"branch", "devel\nfor 7\n1 3", 0, 0, NULL, "it is the last line"},
	    {"usb", "work\nfor 7\nfor 8", 0, 0, NULL, "and comes once"},
	    {"branch", "devel\n1 3\nfor 0", 0, 0, NULL, "a pid is never 0"},
	    {"branch", "devel\n1 3\nfor 042", 0, 0, NULL,
	     "nor written with a zero"},
	    {"branch", "devel\n1 3\nfor 2147483648", 0, 0, NULL,
	     "nor past the largest"},
	    {"branch", "devel\n1 3\nfor -7", 0, 0, NULL, "nor below 0"},
	    {"branch", "devel\n1 3\nfor  7", 0, 0, NULL, "with one space"},
	    {"branch", "devel\n1 3\nfor", 0, 0, NULL, "and a number"},
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		start(0);
		c.coolbox = 1;
		LINK("coolbox", ME, ME, "/usr/bin/coolbox\0daemon");
		struct wire_ask w = wired(rows[i].hint, rows[i].prompt);
		int r = ask(rows[i].hint, rows[i].prompt);
		CHECK(rows[i].ok ? r == 0 && chain_for(&w) == rows[i].pid &&
		                       !strcmp(a.what, rows[i].what) && !a.behalf
		                 : r < 0,
		      rows[i].desc);
	}

	start(0);
	LINK("ssh", ME, ME, "ssh\0git@host");
	LINK("zsh", ME, ME, "-zsh");
	LINK("tundra-frost", ME, ME, "tundra-frost");
	b = c;
	for (int i = 0; i < b.n; i++)
		b.l[i].pid += 1000;
	start(0);
	c.coolbox = 1;
	LINK("coolbox", ME, ME, "/usr/bin/coolbox\0daemon");
	CHECK(ask_for("branch", "devel\n1 3\nfor 5000", &b) == 0 &&
	          a.behalf == 5000 && a.behalf_start == 900 && a.npids == 3 &&
	          a.pids[0] == 5000 && a.pids[2] == 5002 &&
	          !strcmp(a.order, "ssh git@host") && !strcmp(a.who, "coolbox"),
	      "the chain of who it asks for, and its order");
	CHECK(ask_for("branch", "devel\n1 3\nfor 5001", &b) == 0 && !a.behalf &&
	          !a.npids && !*a.order,
	      "a chain of another process is not its own");
	CHECK(ask_for("branch", "devel\n1 3", &b) == 0 && !a.behalf && !a.npids,
	      "nor is it with no for");
	start(0);
	LINK("tundra-askpass", ME, ME, "/usr/bin/tundra-askpass");
	LINK("zsh", ME, ME, "zsh");
	CHECK(ask_for("", "devel\n1 3\nfor 5000", &b) == 0 &&
	          a.kind == ASK_DECLARED && !a.behalf && a.pids[0] == 4000,
	      "only coolbox asks for another");
	struct wire_ask w = wired("branch", "devel\n1 3");
	CHECK(chain_for(&w) == 0, "and with no for, nobody");
}

static void coolbox(void) {
	static const struct {
		const char *hint, *prompt;
		int ok;
		enum ask_kind kind;
		enum ask_answer answer;
		enum field_input input;
		const char *what;
		int attempt, attempts;
		const char *desc;
	} rows[] = {
	    {"branch", "devel\n1 3", 1, ASK_BRANCH, ANSWER_FIELD, INPUT_TEXT,
	     "devel", 1, 3,
	     "coolbox asks the password of a branch, at its attempt"},
	    {"branch", "devel/work\n2 3\n", 1, ASK_BRANCH, ANSWER_FIELD, INPUT_TEXT,
	     "devel/work", 2, 3,
	     "of one inside another, with a new line at the end"},
	    {"pin", "crypto\n3 3", 1, ASK_BRANCH_PIN, ANSWER_FIELD, INPUT_DIGITS,
	     "crypto", 3, 3, "its PIN, in a field of digits"},
	    {"pin", "crypto\n1 1", 1, ASK_BRANCH_PIN, ANSWER_FIELD, INPUT_DIGITS,
	     "crypto", 1, 1, "the one of the day after three failures"},
	    {"recovery", "crypto", 1, ASK_RECOVERY, ANSWER_FIELD, INPUT_WORDS,
	     "crypto", 0, 0, "its recovery code, in a field of words"},
	    {"usb", "work\n", 1, ASK_USB, ANSWER_WAIT, INPUT_TEXT, "work", 0, 0,
	     "its USB, with no field"},
	    {"previous", "usuario\n1 3", 1, ASK_PREVIOUS, ANSWER_FIELD, INPUT_TEXT,
	     "usuario", 1, 3, "the password a branch had, at its attempt"},
	    {"previous", "usuario", 0, 0, 0, 0, NULL, 0, 0, "which always says it"},
	    {"branch", "devel", 0, 0, 0, 0, NULL, 0, 0,
	     "a password always says the attempt"},
	    {"recovery", "crypto\n1 3", 0, 0, 0, 0, NULL, 0, 0,
	     "a code never does"},
	    {"usb", "work\n1 1", 0, 0, 0, 0, NULL, 0, 0, "nor a USB"},
	    {"branch", "devel\n4 3", 0, 0, 0, 0, NULL, 0, 0,
	     "an attempt past the last is refused"},
	    {"branch", "devel\n0 3", 0, 0, 0, 0, NULL, 0, 0,
	     "and one before the first"},
	    {"branch", "devel\n01 3", 0, 0, 0, 0, NULL, 0, 0,
	     "or written with a zero"},
	    {"branch", "devel\n1 100", 0, 0, 0, 0, NULL, 0, 0, "or past 99"},
	    {"branch", "devel\n1  3", 0, 0, 0, 0, NULL, 0, 0, "or with two spaces"},
	    {"branch", "devel\n1 3\nx", 0, 0, 0, 0, NULL, 0, 0,
	     "and nothing after it"},
	    {"branch", "\n1 3", 0, 0, 0, 0, NULL, 0, 0, "a branch has a name"},
	    {"usb", "", 0, 0, 0, 0, NULL, 0, 0, "always"},
	    {"", "devel", 0, 0, 0, 0, NULL, 0, 0,
	     "coolbox never asks with no hint"},
	    {"confirm", "devel", 0, 0, 0, 0, NULL, 0, 0, "nor with one of ssh"},
	};
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		start(0);
		c.coolbox = 1;
		LINK("coolbox", ME, ME, "/usr/bin/coolbox\0daemon\0--password-fd\0003");
		LINK("tundra-icegate", ME, ME, "tundra-icegate");
		int r = ask(rows[i].hint, rows[i].prompt);
		CHECK(rows[i].ok ? r == 0 && a.kind == rows[i].kind &&
		                       a.answer == rows[i].answer &&
		                       a.input == rows[i].input &&
		                       !strcmp(a.what, rows[i].what) &&
		                       a.attempt == rows[i].attempt &&
		                       a.attempts == rows[i].attempts
		                 : r < 0,
		      rows[i].desc);
	}
	start(0);
	c.coolbox = 1;
	LINK("coolbox", ME, ME, "/usr/bin/coolbox\0bar");
	LINK("tundra-borealis", ME, ME, "tundra-borealis");
	CHECK(ask("branch", "w\xd0\xbe\xd0\xb3k\n1 3") == 0 &&
	          !strcmp(a.who, "coolbox") && !*a.order && !*a.detail &&
	          a.asker == 4000 && !a.npids && !a.behalf &&
	          a.marks == TSAFETEXT_MIXED,
	      "the card says coolbox, not who ran it, nor its order");
	CHECK(ask("branch", "a\x1b[2Jb\n1 3") == 0 &&
	          !strcmp(a.what, "a\\x1B[2Jb") && a.marks == TSAFETEXT_CONTROL,
	      "and its branch through tundra-libsafetext");
	start(1);
	LINK("vault", ME, ME, "vault");
	CHECK(ask("branch", "devel\n1 3") == 0 && a.kind == ASK_DECLARED &&
	          !strcmp(a.who, "vault"),
	      "another program asking for a branch only declares");
}

int main(void) {
	parsing();
	coolbox();
	behalf();
	sudo_args();
	ssh_text();
	cards();
	return test_summary();
}
