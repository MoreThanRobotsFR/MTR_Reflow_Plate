/*
 * MTR Reflow Plate - règles d'accès à l'interface web. NON TESTÉ SUR CARTE.
 *
 * Module pur. Tout ce qui n'est pas explicitement libre demande le mot de passe :
 * une nouvelle route de commande est donc protégée sans rien ajouter.
 */
#ifndef WEB_ACCESS_H
#define WEB_ACCESS_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WA_HOSTNAME "mtr-reflow-plate.local"
#define WA_HEADER "X-MTR-Request" /* en-tête qu'un autre site ne peut pas envoyer */
#define WA_PASSWORD_MIN 10
#define WA_PASSWORD_MAX 64

typedef enum {
  WA_ALLOW = 0,
  WA_FOREIGN,    /* 403 : demande venue d'un autre site */
  WA_NEED_SETUP, /* 403 : mot de passe pas encore choisi */
  WA_NEED_AUTH,  /* 401 */
  WA_BUSY        /* 409 : pas de mise à jour pendant la chauffe */
} wa_result_t;

typedef struct {
  bool read_only;     /* GET, HEAD ou OPTIONS */
  const char *path;
  const char *host;   /* en-tête Host */
  const char *origin; /* en-tête Origin, NULL s'il est absent */
  bool has_header;    /* WA_HEADER présent */
  const char *ip;     /* adresse de la carte */
  bool password_set;
  bool auth_ok;
  bool heating;
} wa_request_t;

wa_result_t wa_check(const wa_request_t *r);
/* 10 à 64 caractères ASCII imprimables : les navigateurs n'encodent pas tous
 * les accents de la même façon. */
bool wa_password_ok(const char *password);

#ifdef __cplusplus
}
#endif
#endif
