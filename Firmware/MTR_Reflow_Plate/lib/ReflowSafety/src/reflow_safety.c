/* MTR Reflow Plate - logique de sécurité. NON TESTÉ SUR CARTE. */
#include "reflow_safety.h"

#include <stddef.h>
#include <string.h>

static bool sample_fresh(const rs_state_t *s, uint32_t now) {
  return s->sample_ok && (uint32_t)(now - s->sample_ms) <= RS_SAMPLE_MAX_AGE_MS;
}

void rs_init(rs_state_t *s, rs_fault_t boot_fault) {
  memset(s, 0, sizeof *s);
  s->fault = boot_fault;
}

void rs_trip(rs_state_t *s, rs_fault_t cause) {
  s->running = false;
  if (s->fault == RS_FAULT_NONE) s->fault = cause;
}

static rs_fault_t check_sample(const rs_state_t *s, uint32_t now, bool chip_ok, uint8_t chip_status,
                               float temp) {
  if (!chip_ok) return RS_FAULT_COMM;
  if (chip_status != 0) return RS_FAULT_SENSOR;
  if (!(temp >= RS_PLAUSIBLE_MIN_C)) return RS_FAULT_IMPLAUSIBLE; /* vrai aussi pour NaN */
  if (temp >= RS_CUTOFF_C) return RS_FAULT_OVERTEMP;
  if (s->running && !sample_fresh(s, now)) return RS_FAULT_STALE;
  if (sample_fresh(s, now)) {
    float step = temp - s->temp;
    if (step > RS_MAX_STEP_C || step < -RS_MAX_STEP_C) return RS_FAULT_JUMP;
  }
  return RS_FAULT_NONE;
}

void rs_sample(rs_state_t *s, uint32_t now, bool chip_ok, uint8_t chip_status, float temp) {
  rs_fault_t cause = check_sample(s, now, chip_ok, chip_status, temp);
  if (cause != RS_FAULT_NONE) {
    if (s->fault == RS_FAULT_NONE) s->chip_status = chip_status;
    rs_trip(s, cause);
  }
  /* Une plaque trop chaude reste une mesure lisible : la remise à zéro attend
   * qu'elle refroidisse. Après un saut, la nouvelle valeur sert de référence. */
  s->sample_ok = cause == RS_FAULT_NONE || cause == RS_FAULT_OVERTEMP || cause == RS_FAULT_JUMP ||
                 cause == RS_FAULT_STALE;
  s->temp = temp;
  s->sample_ms = now;
}

bool rs_start(rs_state_t *s, uint32_t now) {
  if (s->fault != RS_FAULT_NONE || !sample_fresh(s, now)) return false;
  if (!s->running) {
    s->running = true;
    s->start_ms = now;
    s->rise_active = false;
  }
  return true;
}

void rs_stop(rs_state_t *s) { s->running = false; }

/* Vrai si la plaque devrait monter mais ne monte pas. */
static bool no_rise(rs_state_t *s, uint32_t now, float setpoint) {
  if (setpoint - s->temp <= RS_RISE_ERROR_C) {
    s->rise_active = false;
    return false;
  }
  if (!s->rise_active || s->temp - s->rise_ref >= RS_RISE_MIN_C) {
    s->rise_active = true;
    s->rise_ref = s->temp;
    s->rise_ms = now;
    return false;
  }
  return s->rise_ref - s->temp >= RS_RISE_DROP_C || (uint32_t)(now - s->rise_ms) >= RS_RISE_WINDOW_MS;
}

uint8_t rs_output(rs_state_t *s, uint32_t now, float setpoint, double pid) {
  if (s->fault != RS_FAULT_NONE || !s->running) return 0;
  if (!sample_fresh(s, now)) rs_trip(s, RS_FAULT_STALE);
  else if ((uint32_t)(now - s->start_ms) >= RS_MAX_RUN_MS) rs_trip(s, RS_FAULT_TOO_LONG);
  else if (no_rise(s, now, setpoint)) rs_trip(s, RS_FAULT_NO_RISE);
  if (s->fault != RS_FAULT_NONE) return 0;
  if (!(setpoint >= 0 && setpoint <= RS_SETPOINT_MAX_C)) return 0;
  if (!(pid > 0)) return 0; /* vrai aussi pour NaN */
  return pid >= 255 ? 255 : (uint8_t)pid;
}

bool rs_reset(rs_state_t *s, uint32_t now) {
  if (!sample_fresh(s, now) || s->temp > RS_SETPOINT_MAX_C) return false;
  s->fault = RS_FAULT_NONE;
  s->chip_status = 0;
  s->running = false;
  return true;
}

bool rs_parse_temp(const char *text, float *out) {
  if (text == NULL || *text < '0' || *text > '9') return false;
  float value = 0;
  for (; *text >= '0' && *text <= '9'; text++) {
    value = value * 10 + (float)(*text - '0');
    if (value > RS_SETPOINT_MAX_C) return false;
  }
  if (*text == '.') {
    text++;
    if (*text < '0' || *text > '9') return false;
    for (float unit = 0.1f; *text >= '0' && *text <= '9'; text++, unit /= 10) {
      value += (float)(*text - '0') * unit;
    }
  }
  if (*text != '\0' || value > RS_SETPOINT_MAX_C) return false;
  *out = value;
  return true;
}

bool rs_parse_ms(const char *text, uint32_t *out) {
  if (text == NULL || *text == '\0') return false;
  uint32_t value = 0;
  for (; *text != '\0'; text++) {
    if (*text < '0' || *text > '9') return false;
    value = value * 10 + (uint32_t)(*text - '0');
    if (value > RS_MAX_PROFILE_MS) return false;
  }
  *out = value;
  return true;
}

bool rs_profile_ok(uint32_t zone1, uint32_t zone2, uint32_t zone3) {
  return (uint64_t)zone1 + zone2 + zone3 <= RS_MAX_PROFILE_MS;
}

uint16_t rs_rtd_threshold(float ohm, float rref) {
  return (uint16_t)((uint16_t)(ohm / rref * 32768.0f + 0.5f) << 1);
}

static const struct {
  const char *code;
  const char *text;
} FAULTS[RS_FAULT_COUNT] = {
    {"aucun", "Aucun défaut"},
    {"liaison_sonde", "Le MAX31865 ne répond plus ou a redémarré"},
    {"defaut_sonde", "Sonde en défaut : coupée, en court-circuit ou mal branchée"},
    {"mesure_invalide", "Température illisible ou trop basse"},
    {"saut_mesure", "Saut de température impossible"},
    {"mesure_ancienne", "Mesure de température trop ancienne"},
    {"surchauffe", "Température de coupure atteinte. Si elle monte encore, débranchez le secteur"},
    {"sans_montee", "La plaque chauffe sans montée de température : sonde décollée ?"},
    {"duree_max", "Durée maximale de chauffe dépassée"},
    {"redemarrage", "Redémarrage par le chien de garde ou après un plantage"},
    {"fichiers", "Fichiers de l'interface illisibles"},
};

static unsigned index_of(rs_fault_t fault) {
  /* Valeur inconnue (mémoire flash abîmée, autre version) : traitée comme un redémarrage anormal. */
  return (unsigned)fault < RS_FAULT_COUNT ? (unsigned)fault : RS_FAULT_WATCHDOG;
}
const char *rs_fault_code(rs_fault_t fault) { return FAULTS[index_of(fault)].code; }
const char *rs_fault_text(rs_fault_t fault) { return FAULTS[index_of(fault)].text; }

rs_button_event_t rs_button(rs_button_t *b, bool down, uint32_t now) {
  uint32_t held = now - b->since;
  if (down && !b->down) {
    b->down = true;
    b->done = false;
    b->since = now;
    return RS_BUTTON_PRESSED;
  }
  if (down && !b->done && held >= RS_BUTTON_ERASE_MS) {
    b->done = true;
    return RS_BUTTON_ERASE;
  }
  if (!down && b->down) {
    b->down = false;
    if (!b->done && held >= RS_BUTTON_ACK_MS && held < RS_BUTTON_ERASE_MS) return RS_BUTTON_ACK;
  }
  return RS_BUTTON_NONE;
}
