/* MTR Reflow Plate - règles d'accès à l'interface web. NON TESTÉ SUR CARTE. */
#include "web_access.h"

#include <stddef.h>
#include <string.h>

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

/* Compare un hôte, sans la casse et avec un « :80 » facultatif. */
static bool same_host(const char *host, const char *expected) {
  if (*expected == '\0') return false;
  for (; *expected != '\0'; host++, expected++)
    if (lower(*host) != lower(*expected)) return false;
  return *host == '\0' || strcmp(host, ":80") == 0;
}

/* Un autre site peut envoyer un formulaire vers la carte, et le navigateur y
 * joint le mot de passe. Il ne peut ni imiter Origin ni ajouter notre en-tête. */
static bool from_our_page(const wa_request_t *r) {
  static const char scheme[] = "http://";
  if (r->host == NULL || !(same_host(r->host, r->ip) || same_host(r->host, WA_HOSTNAME))) return false;
  if (r->origin == NULL) return r->has_header;
  if (strncmp(r->origin, scheme, sizeof scheme - 1) != 0) return false;
  const char *site = r->origin + sizeof scheme - 1;
  return same_host(site, same_host(r->host, r->ip) ? r->ip : WA_HOSTNAME);
}

wa_result_t wa_check(const wa_request_t *r) {
  bool update = strncmp(r->path, "/update", 7) == 0;
  if (r->read_only && !update) return WA_ALLOW;
  if (!r->read_only && strcmp(r->path, "/stop") == 0) return WA_ALLOW; /* arrêt d'urgence */

  bool first_setup = !r->password_set && !r->read_only && strcmp(r->path, "/setup") == 0;
  if (!r->password_set && !first_setup) return WA_NEED_SETUP;
  if (!r->read_only && !from_our_page(r)) return WA_FOREIGN;
  if (first_setup) return WA_ALLOW;
  if (!r->auth_ok) return WA_NEED_AUTH;
  if (update && r->heating) return WA_BUSY;
  return WA_ALLOW;
}

bool wa_password_ok(const char *password) {
  if (password == NULL) return false;
  size_t length = strlen(password);
  if (length < WA_PASSWORD_MIN || length > WA_PASSWORD_MAX) return false;
  for (; *password != '\0'; password++)
    if (*password < 0x20 || *password > 0x7E) return false;
  return true;
}
