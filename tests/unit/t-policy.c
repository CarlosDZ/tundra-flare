#include "policy.c"
#include "test.h"

static struct policy p;
static char err[128];

static int parse(const char *t) {
	err[0] = '\0';
	return policy_parse(t, strlen(t), &p, err, sizeof(err));
}

int main(void) {
	CHECK(parse("") == 0 && p.dbus.pass && p.dbus.life == 10 &&
	          !p.dbus.locked && p.networkd.locked &&
	          p.networkd.life == POLICY_ATTENDED && p.blueice.wmax == 255,
	      "with nothing written: D-Bus lives 10 s and waits for the lock, the "
	      "daemons stay and show");
	CHECK(parse("dbus {\n\tcolors = accent warn\n\tfallback = accent\n"
	            "\tlife = 8\n\tweight = 0 100\n\tcritical = 90\n}\n"
	            "networkd {\n\tcolors = warn alert\n\tweight = 0 140\n"
	            "\tlocked = show\n}\n") == 0 &&
	          p.dbus.ncolors == 2 && p.dbus.life == 8 &&
	          p.dbus.critical == 90 && p.networkd.wmax == 140,
	      "a policy for D-Bus and for networkd");
	CHECK(parse("program {\n\texe = /usr/bin/howl\n\tcolors = accent alert\n"
	            "\tlife = attended\n\tweight = 50 200\n}\n"
	            "dbus {\n\tcolors = accent warn\n\tlife = 8\n"
	            "\tweight = 0 100\n}\n") == 0,
	      "and for one program");
	struct rule r;
	policy_program(&p, "/usr/bin/howl", &r);
	CHECK(r.life == 8 && r.wmin == 50 && r.wmax == 100 && r.ncolors == 1 &&
	          !strcmp(r.colors[0], "accent"),
	      "a program stays within D-Bus: life, weight and colors");
	policy_program(&p, "/usr/bin/other", &r);
	CHECK(r.wmin == 0 && r.wmax == 100 && r.ncolors == 2,
	      "any other program gets D-Bus as it is");
	CHECK(parse("dbus {\n\tpass = no\n}\nprogram {\n\texe = /usr/bin/a\n}\n") ==
	          0,
	      "D-Bus closed");
	policy_program(&p, "/usr/bin/a", &r);
	CHECK(!r.pass, "closes every program");
	CHECK(!strcmp(policy_color(&p.dbus, "accent"), "accent") &&
	          !strcmp(policy_color(&p.dbus, "alert"), "accent") &&
	          !strcmp(policy_color(&p.dbus, NULL), "accent"),
	      "a color not allowed gets the fallback");
	CHECK(parse("lamp {\n}\n") < 0 &&
	          !strcmp(err, "line 1: unknown origin lamp"),
	      "only known origins");
	CHECK(parse("dbus {\n}\ndbus {\n}\n") < 0 &&
	          !strcmp(err, "line 3: twice dbus"),
	      "each once");
	CHECK(parse("program {\n\tlife = 3\n}\n") < 0 &&
	          !strcmp(err, "line 1: a program without exe"),
	      "a program says which");
	CHECK(parse("dbus {\n\tweight = 9 3\n}\n") < 0 &&
	          parse("dbus {\n\tlife = 0\n}\n") < 0 &&
	          parse("dbus {\n\tlocked = maybe\n}\n") < 0 &&
	          parse("dbus {\n\tcolors = Red!\n}\n") < 0 &&
	          parse("pass = yes\n") < 0,
	      "bad weights, lives, lock, colors and keys outside a block");
	FILE *f = fopen("data/flare", "r");
	char buf[4096];
	size_t n = f ? fread(buf, 1, sizeof(buf), f) : 0;
	if (f)
		fclose(f);
	CHECK(n && policy_parse(buf, n, &p, err, sizeof(err)) == 0 &&
	          !p.dbus.locked && p.networkd.locked && p.networkd.ncolors == 2 &&
	          p.blueice.wmax == 255,
	      "the policy that comes with flare");
	return test_summary();
}
