#include <string.h>

#include "check.h"
#include "web_access.h"

#define IP "192.168.1.20"

/* Commande normale, envoyée par l'interface avec le bon mot de passe. */
static wa_request_t cmd(const char *path) {
  wa_request_t r = {false, path, IP, "http://" IP, true, IP, true, true, false};
  return r;
}
static const char *COMMANDS[] = {"/start", "/manu", "/manuStart", "/manuStop", "/params", "/manuSetTemperature",
                                 "/faultReset", "/setup", "/update", "/nouvelle-route", "/stop/x", "/"};
#define EACH(i) for (unsigned i = 0; i < sizeof COMMANDS / sizeof *COMMANDS; i++)

static void owner_is_allowed(void) { EACH(i) { wa_request_t r = cmd(COMMANDS[i]); CHECK(wa_check(&r) == WA_ALLOW); } }
static void commands_need_the_password(void) {
  EACH(i) { wa_request_t r = cmd(COMMANDS[i]); r.auth_ok = false; CHECK(wa_check(&r) == WA_NEED_AUTH); }
}
static void nothing_works_before_setup(void) {
  EACH(i) {
    wa_request_t r = cmd(COMMANDS[i]); r.password_set = false; r.auth_ok = false;
    CHECK(wa_check(&r) == (strcmp(COMMANDS[i], "/setup") ? WA_NEED_SETUP : WA_ALLOW));
  }
}
static void other_sites_are_refused(void) {
  static const char *origins[] = {"http://evil.example", "https://" IP, "null", "", "http://" IP ".evil.example",
                                  "http://192.168.1.2", "http://" IP ":8080"};
  EACH(i) for (unsigned j = 0; j < sizeof origins / sizeof *origins; j++) {
    wa_request_t r = cmd(COMMANDS[i]); r.origin = origins[j]; CHECK(wa_check(&r) == WA_FOREIGN);
    r.password_set = false; r.auth_ok = false;
    CHECK(wa_check(&r) == (strcmp(COMMANDS[i], "/setup") ? WA_NEED_SETUP : WA_FOREIGN));
  }
}
static void origin_or_header_is_required(void) {
  wa_request_t r = cmd("/start");
  r.has_header = false; CHECK(wa_check(&r) == WA_ALLOW); /* page de mise à jour : Origin seul */
  r.origin = NULL; CHECK(wa_check(&r) == WA_FOREIGN);
  r.has_header = true; CHECK(wa_check(&r) == WA_ALLOW); /* script : en-tête seul */
}
/* DNS rebinding : le nom du site pirate pointe vers la carte. */
static void only_known_hosts(void) {
  wa_request_t r = cmd("/setup");
  r.host = "evil.example"; r.origin = "http://evil.example"; CHECK(wa_check(&r) == WA_FOREIGN);
  r.password_set = false; CHECK(wa_check(&r) == WA_FOREIGN);
  r.host = ""; r.origin = NULL; CHECK(wa_check(&r) == WA_FOREIGN);
  r.host = NULL; CHECK(wa_check(&r) == WA_FOREIGN);
  r.host = WA_HOSTNAME; r.origin = "http://" WA_HOSTNAME; CHECK(wa_check(&r) == WA_ALLOW);
  r.host = "MTR-Reflow-Plate.local:80"; r.origin = "http://mtr-reflow-plate.local"; CHECK(wa_check(&r) == WA_ALLOW);
  r.host = WA_HOSTNAME ".evil.example"; r.origin = NULL; CHECK(wa_check(&r) == WA_FOREIGN);
  r.host = IP ":8080"; CHECK(wa_check(&r) == WA_FOREIGN);
}
static void emergency_stop_is_always_open(void) {
  wa_request_t r = {false, "/stop", "x", "http://evil.example", false, IP, false, false, true};
  CHECK(wa_check(&r) == WA_ALLOW);
  r.password_set = true; CHECK(wa_check(&r) == WA_ALLOW);
}
static void reading_is_open_except_update(void) {
  static const char *pages[] = {"/", "/status", "/readTemperature", "/setup", "/chart"};
  wa_request_t r = {true, "", "x", NULL, false, IP, true, false, true};
  for (unsigned i = 0; i < 5; i++) { r.path = pages[i]; CHECK(wa_check(&r) == WA_ALLOW); }
  r.heating = false;
  r.path = "/update"; CHECK(wa_check(&r) == WA_NEED_AUTH);
  r.path = "/update/identity"; CHECK(wa_check(&r) == WA_NEED_AUTH);
  r.auth_ok = true; CHECK(wa_check(&r) == WA_ALLOW);
  r.password_set = false; CHECK(wa_check(&r) == WA_NEED_SETUP);
}
static void no_update_while_heating(void) {
  wa_request_t r = cmd("/update"); r.heating = true; CHECK(wa_check(&r) == WA_BUSY);
  r.auth_ok = false; CHECK(wa_check(&r) == WA_NEED_AUTH);
}
static void passwords(void) {
  char p[80];
  CHECK(!wa_password_ok(NULL)); CHECK(!wa_password_ok("")); CHECK(!wa_password_ok("123456789"));
  CHECK(wa_password_ok("1234567890")); CHECK(wa_password_ok("a b:c\"d'e%&+"));
  CHECK(!wa_password_ok("motdepass\xC3\xA9 long")); CHECK(!wa_password_ok("tabulation\tici"));
  memset(p, 'a', sizeof p); p[64] = 0; CHECK(wa_password_ok(p)); p[64] = 'a'; p[65] = 0; CHECK(!wa_password_ok(p));
}

int main(void) {
  owner_is_allowed(); commands_need_the_password(); nothing_works_before_setup(); other_sites_are_refused();
  origin_or_header_is_required(); only_known_hosts(); emergency_stop_is_always_open(); reading_is_open_except_update();
  no_update_while_heating(); passwords();
  return REPORT();
}
