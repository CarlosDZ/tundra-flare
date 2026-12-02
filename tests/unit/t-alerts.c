#include "alerts.c"
#include "test.h"

int main(void) {
	struct alert_msg m;
	CHECK(alerts_line("ALERT 7 casa alert 111/8 stop by tundra-blueice-arp on "
	                  "enp8s0 ts 1762171512.347 reply force,disconnect info "
	                  "case D gw 10.77.0.1 -- gateway impersonation",
	                  &m) == 0 &&
	          m.kind == ALERT_NEW && m.id == 7 && m.level == 8 &&
	          !strcmp(m.by, "tundra-blueice-arp") && !strcmp(m.on, "enp8s0") &&
	          !strcmp(m.kase, "D") && m.noptions == 2 &&
	          !strcmp(m.option[0], "force") &&
	          !strcmp(m.option[1], "disconnect") &&
	          !strcmp(m.text, "gateway impersonation"),
	      "an alert of networkd: its id, level, who, where, options and text");
	CHECK(alerts_line("event alert-closed 7 force", &m) == 0 &&
	          m.kind == ALERT_CLOSED && m.id == 7,
	      "an alert closed");
	CHECK(alerts_line("event connected enp8s0 casa", &m) < 0 &&
	          alerts_line("ALERT x casa alert 111/8", &m) < 0 &&
	          alerts_line("ALERT 0 casa alert 111/8 stop by a on b ts 1 reply "
	                      "ack info case A -- t",
	                      &m) < 0 &&
	          alerts_line("ALERT 3 casa nonsense", &m) < 0,
	      "anything else is not an alert");
	return test_summary();
}
