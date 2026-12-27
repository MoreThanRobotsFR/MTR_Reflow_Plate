/* Cycle par défaut sur un modèle de plaque simplifié. Les puissances et les
 * retards sont supposés, pas mesurés : ce test vérifie la logique, pas le montage. */
#include "check.h"
#include "reflow_safety.h"

typedef struct { float plate, probe, max_seen; rs_state_t s; } sim_t;

/* Rejoue un cycle ; detach_s : instant où la sonde se décolle (0 = jamais). */
static sim_t cycle(float heat_rate, float lag_s, uint32_t detach_s) {
  sim_t m = {25, 25, 25, {0}};
  rs_init(&m.s, RS_FAULT_NONE);
  rs_sample(&m.s, 0, true, 0, 25);
  CHECK(rs_start(&m.s, 0));
  float integral = 0;
  for (uint32_t t = 100; t < 900000; t += 100) {
    float target = t < 60000 ? 90 : t < 160000 ? 120 : 150;
    if (t >= 250000) rs_stop(&m.s);
    float error = target - m.probe;
    integral = error > 10 || error < -10 ? integral : integral + error * 0.1f;
    double pid = error > 10 ? 255 : error < -10 ? 0 : 100 * error + 0.5 * integral;
    rs_sample(&m.s, t, true, 0, m.probe);
    uint8_t duty = rs_output(&m.s, t, target, pid);
    if (m.s.fault != RS_FAULT_NONE) CHECK(duty == 0);
    m.plate += 0.1f * (heat_rate * (float)duty / 255 - (m.plate - 25) * 0.002f);
    float seen = detach_s && t >= detach_s * 1000 ? 25 : m.plate;
    m.probe += 0.1f * (seen - m.probe) / lag_s;
    if (m.plate > m.max_seen) m.max_seen = m.plate;
  }
  CHECK(!m.s.running);
  return m;
}

int main(void) {
  static const float rates[] = {0.8f, 1, 2, 3};
  static const float lags[] = {1, 3, 6};
  for (unsigned i = 0; i < 4; i++)
    for (unsigned j = 0; j < 3; j++) {
      sim_t ok = cycle(rates[i], lags[j], 0);
      printf("chauffe %.1f C/s, retard sonde %.0f s : max %.0f C, defaut %s\n", (double)rates[i], (double)lags[j],
             (double)ok.max_seen, rs_fault_code(ok.s.fault));
      CHECK(ok.s.fault == RS_FAULT_NONE);
      CHECK(ok.max_seen < RS_CUTOFF_C);
      for (uint32_t at = 5; at < 200; at += 15) CHECK(cycle(rates[i], lags[j], at).s.fault != RS_FAULT_NONE);
    }
  sim_t worst = cycle(3, 3, 200);
  printf("sonde decollee a 200 s, 3 C/s : plaque a %.0f C avant coupure (%s)\n", (double)worst.max_seen,
         rs_fault_code(worst.s.fault));
  CHECK(worst.max_seen < 200);
  return REPORT();
}
