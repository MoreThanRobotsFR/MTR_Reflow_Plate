/*
 * MTR Reflow Plate - logique de sécurité de la chauffe.
 *
 * NON TESTÉ SUR CARTE : vérifié par compilation et par des tests sur ordinateur.
 *
 * Module pur : pas d'Arduino, pas d'horloge ni d'accès matériel. L'appelant
 * fournit l'heure (millis) et la mesure. Voir test/host/.
 */
#ifndef REFLOW_SAFETY_H
#define REFLOW_SAFETY_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Températures (°C). Fiche NC722 (Docs/NC722-Solder-Paste-TDS.pdf), tableau
 * « Reflow Parameter » : pic de 155 à 170 °C, liquidus de l'alliage à 138 °C.
 * Constantes du firmware : aucune route de l'API ne peut les modifier. */
#define RS_SETPOINT_MAX_C 170.0f /* haut de la plage de pic de la fiche */
#define RS_CUTOFF_C 185.0f       /* coupure absolue : 15 °C de marge, à confirmer sur carte */
#define RS_PLAUSIBLE_MIN_C (-10.0f)

/* Choix de conception, non mesurés sur le montage : à ajuster après essai. */
#define RS_MAX_STEP_C 10.0f         /* saut maximal entre deux mesures */
#define RS_SAMPLE_MAX_AGE_MS 2000u  /* âge maximal d'une mesure */
#define RS_RISE_ERROR_C 5.0f        /* surveillé si la consigne est plus haute de cet écart */
#define RS_RISE_WINDOW_MS 30000u    /* délai accordé pour monter de RS_RISE_MIN_C */
#define RS_RISE_MIN_C 3.0f
#define RS_RISE_DROP_C 5.0f         /* baisse sous pleine chauffe : coupure sans attendre le délai */
#define RS_MAX_RUN_MS 600000u       /* durée totale de chauffe : 10 min */
#define RS_MAX_PROFILE_MS 480000u   /* somme des trois zones : 8 min */

/* Seuils du MAX31865, en ohms (PT100, table 9 de sa fiche technique, p. 20). */
#define RS_RTD_LOW_OHM 92.16f   /* -20 °C : sonde en court-circuit en dessous */
#define RS_RTD_HIGH_OHM 194.10f /* 250 °C : sonde ouverte au-dessus */

typedef enum {
  RS_FAULT_NONE = 0,
  RS_FAULT_COMM,        /* MAX31865 muet ou réinitialisé */
  RS_FAULT_SENSOR,      /* défaut signalé par le MAX31865 */
  RS_FAULT_IMPLAUSIBLE, /* mesure illisible ou trop basse */
  RS_FAULT_JUMP,        /* saut impossible entre deux mesures */
  RS_FAULT_STALE,       /* mesure trop ancienne */
  RS_FAULT_OVERTEMP,    /* température de coupure atteinte */
  RS_FAULT_NO_RISE,     /* chauffe sans montée : sonde décollée ? */
  RS_FAULT_TOO_LONG,    /* durée totale dépassée */
  RS_FAULT_WATCHDOG,    /* redémarrage par le chien de garde ou plantage */
  RS_FAULT_STORAGE,     /* fichiers de l'interface illisibles */
  RS_FAULT_COUNT
} rs_fault_t;

typedef struct {
  rs_fault_t fault; /* première cause, verrouillée jusqu'à rs_reset() */
  uint8_t chip_status;
  bool running;
  uint32_t start_ms;
  bool sample_ok;
  float temp;
  uint32_t sample_ms;
  bool rise_active;
  float rise_ref;
  uint32_t rise_ms;
} rs_state_t;

/* Toujours à l'arrêt. boot_fault : défaut enregistré avant le redémarrage. */
void rs_init(rs_state_t *s, rs_fault_t boot_fault);
/* Coupe et verrouille. Seule la première cause est gardée. */
void rs_trip(rs_state_t *s, rs_fault_t cause);
void rs_sample(rs_state_t *s, uint32_t now, bool chip_ok, uint8_t chip_status, float temp);
/* Vrai si la chauffe est autorisée. Sans effet si elle tourne déjà. */
bool rs_start(rs_state_t *s, uint32_t now);
void rs_stop(rs_state_t *s);
/* Seule source de la commande du relais, à appeler à chaque tour : 0 à 255. */
uint8_t rs_output(rs_state_t *s, uint32_t now, float setpoint, double pid);
/* Remise à zéro manuelle. Refusée sans mesure saine ou si la plaque est trop
 * chaude. Ne relance jamais la chauffe. */
bool rs_reset(rs_state_t *s, uint32_t now);

/* Lecture stricte des paramètres de l'API : faux si illisible ou hors bornes. */
bool rs_parse_temp(const char *text, float *out);
bool rs_parse_ms(const char *text, uint32_t *out);
bool rs_profile_ok(uint32_t zone1, uint32_t zone2, uint32_t zone3);

/* Valeur d'un registre de seuil du MAX31865 (15 bits décalés, table 6, p. 16). */
uint16_t rs_rtd_threshold(float ohm, float rref);
const char *rs_fault_code(rs_fault_t fault);
const char *rs_fault_text(rs_fault_t fault);

/* Bouton, sans attente bloquante. */
#define RS_BUTTON_ACK_MS 300u
#define RS_BUTTON_ERASE_MS 3000u
typedef enum {
  RS_BUTTON_NONE = 0,
  RS_BUTTON_PRESSED, /* dès l'appui : arrêter la chauffe */
  RS_BUTTON_ACK,     /* relâché entre 0,3 et 3 s : remise à zéro du défaut */
  RS_BUTTON_ERASE    /* tenu 3 s : effacer la configuration */
} rs_button_event_t;
typedef struct {
  bool down;
  bool done;
  uint32_t since;
} rs_button_t;
rs_button_event_t rs_button(rs_button_t *b, bool down, uint32_t now);

#ifdef __cplusplus
}
#endif
#endif
