#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "reflow_safety.h"

static rs_state_t s;
static uint32_t t;

static void boot(void) { t = 1000; rs_init(&s, RS_FAULT_NONE); }
static void good(float temp) { rs_sample(&s, t, true, 0, temp); }
static uint8_t out(float setpoint) { return rs_output(&s, t, setpoint, 255); }
static void run_at(float temp) { boot(); good(temp); CHECK(rs_start(&s, t)); }
/* La chauffe est coupée, la cause est la bonne, et rien ne repart seul. */
static void check_latched(rs_fault_t cause) {
  CHECK(s.fault == cause);
  CHECK(!s.running);
  CHECK(out(150) == 0);
  for (int i = 0; i < 20; i++) { t += 100; good(25); CHECK(out(150) == 0); }
  CHECK(s.fault == cause);
  CHECK(!rs_start(&s, t));
  CHECK(out(150) == 0);
}

static void boots_off(void) {
  memset(&s, 0xFF, sizeof s);
  rs_init(&s, RS_FAULT_NONE);
  CHECK(s.fault == RS_FAULT_NONE && !s.running);
  CHECK(rs_output(&s, 0, 150, 255) == 0);
}
static void needs_a_sample_to_start(void) { boot(); CHECK(!rs_start(&s, t)); CHECK(out(150) == 0); }
static void needs_a_recent_sample_to_start(void) {
  boot(); good(25); t += RS_SAMPLE_MAX_AGE_MS + 1; CHECK(!rs_start(&s, t));
}
static void does_not_heat_without_start(void) { boot(); good(25); CHECK(out(150) == 0); }
static void heats_when_healthy(void) { run_at(25); CHECK(out(150) == 255); CHECK(s.fault == RS_FAULT_NONE); }
static void stop_cuts(void) { run_at(25); rs_stop(&s); CHECK(out(150) == 0); CHECK(s.fault == RS_FAULT_NONE); }
static void boot_fault_stays_locked(void) {
  rs_init(&s, RS_FAULT_OVERTEMP); t = 1000; good(25); check_latched(RS_FAULT_OVERTEMP);
}

static void every_chip_fault_bit_trips(void) {
  for (int bit = 2; bit < 8; bit++) {
    run_at(100); t += 100;
    rs_sample(&s, t, true, (uint8_t)(1u << bit), 100);
    CHECK(s.chip_status == (1u << bit));
    check_latched(RS_FAULT_SENSOR);
  }
}
static void dead_chip_trips(void) { run_at(100); t += 100; rs_sample(&s, t, false, 0xFF, 100); check_latched(RS_FAULT_COMM); }
static void nan_trips(void) { run_at(100); t += 100; good(NAN); check_latched(RS_FAULT_IMPLAUSIBLE); }
static void too_cold_trips(void) { run_at(-5); t += 100; good(-10.1f); check_latched(RS_FAULT_IMPLAUSIBLE); }
static void infinite_trips(void) { run_at(100); t += 100; good(INFINITY); check_latched(RS_FAULT_OVERTEMP); }
static void jump_down_trips(void) { run_at(100); t += 100; good(89.9f); check_latched(RS_FAULT_JUMP); }
static void jump_up_trips(void) { run_at(100); t += 100; good(110.1f); check_latched(RS_FAULT_JUMP); }
static void cutoff_trips(void) { run_at(180); t += 100; good(RS_CUTOFF_C); check_latched(RS_FAULT_OVERTEMP); }
static void below_cutoff_does_not_trip(void) { run_at(180); t += 100; good(RS_CUTOFF_C - 0.1f); CHECK(s.fault == RS_FAULT_NONE); }
static void cutoff_trips_even_when_idle(void) { boot(); good(RS_CUTOFF_C); check_latched(RS_FAULT_OVERTEMP); }
static void frozen_measure_trips(void) {
  run_at(100); t += RS_SAMPLE_MAX_AGE_MS; CHECK(out(150) == 255);
  t += 1; CHECK(out(150) == 0); check_latched(RS_FAULT_STALE);
}
static void late_measure_trips(void) {
  run_at(100); t += RS_SAMPLE_MAX_AGE_MS + 1; good(100); check_latched(RS_FAULT_STALE);
}
static void late_measure_when_idle_is_accepted(void) {
  boot(); good(25); t += 60000; good(60); CHECK(s.fault == RS_FAULT_NONE);
}
static void first_cause_is_kept(void) {
  run_at(100); t += 100; good(NAN); rs_trip(&s, RS_FAULT_WATCHDOG); CHECK(s.fault == RS_FAULT_IMPLAUSIBLE);
}

/* Fait avancer le temps avec une pente donnée (°C/s) ; rend le temps écoulé. */
static uint32_t drive(float *temp, float slope, float setpoint, uint32_t max_ms) {
  uint32_t t0 = t;
  while (t - t0 < max_ms && s.fault == RS_FAULT_NONE) {
    t += 100; *temp += slope * 0.1f; good(*temp); out(setpoint);
  }
  return t - t0;
}
static void loose_probe_trips(void) {
  float x = 25; run_at(x); uint32_t e = drive(&x, 0, 150, 120000);
  CHECK(e >= RS_RISE_WINDOW_MS && e <= RS_RISE_WINDOW_MS + 200); check_latched(RS_FAULT_NO_RISE);
}
static void falling_probe_trips(void) {
  float x = 140; run_at(x); drive(&x, -1, 150, 120000); check_latched(RS_FAULT_NO_RISE);
}
static void loose_probe_on_plateau_trips(void) {
  float x = 150; run_at(x); drive(&x, 0, 150, 60000); CHECK(s.fault == RS_FAULT_NONE);
  drive(&x, -0.5f, 150, 60000); check_latched(RS_FAULT_NO_RISE);
}
static void drop_while_heating_trips_at_once(void) {
  /* Sonde décollée sur le palier : inutile d'attendre les 30 s. */
  float x = 150; run_at(x); drive(&x, 0, 150, 5000);
  uint32_t e = drive(&x, -2, 150, 60000); CHECK(e <= 6000); check_latched(RS_FAULT_NO_RISE);
}
static void small_dip_is_accepted(void) {
  float x = 150; run_at(x); drive(&x, -2, 150, 4000); CHECK(s.fault == RS_FAULT_NONE);
  drive(&x, 1, 150, 8000); drive(&x, 0, 150, 60000); CHECK(s.fault == RS_FAULT_NONE);
}
static void slow_rise_is_accepted(void) {
  float x = 25; run_at(x); drive(&x, 0.2f, 150, 200000); CHECK(s.fault == RS_FAULT_NONE);
}
static void plateau_is_accepted(void) {
  float x = 150; run_at(x); drive(&x, 0, 150, 300000); CHECK(s.fault == RS_FAULT_NONE);
}
static void too_long_trips(void) {
  float x = 150; run_at(x); uint32_t e = drive(&x, 0, 150, 2 * RS_MAX_RUN_MS);
  CHECK(e == RS_MAX_RUN_MS); check_latched(RS_FAULT_TOO_LONG);
}
static void start_again_does_not_extend(void) {
  float x = 150; run_at(x); drive(&x, 0, 150, RS_MAX_RUN_MS / 2);
  CHECK(rs_start(&s, t)); drive(&x, 0, 150, RS_MAX_RUN_MS / 2); CHECK(s.fault == RS_FAULT_TOO_LONG);
}
static void clock_rollover(void) {
  float x = 150; t = 0xFFFFFFFFu - 5000; rs_init(&s, RS_FAULT_NONE); good(x); CHECK(rs_start(&s, t));
  drive(&x, 0, 150, 20000); CHECK(s.fault == RS_FAULT_NONE); CHECK(out(150) == 255);
}

static void output_is_bounded(void) {
  run_at(100);
  CHECK(rs_output(&s, t, 150, 1e9) == 255);
  CHECK(rs_output(&s, t, 150, -3) == 0);
  CHECK(rs_output(&s, t, 150, (double)NAN) == 0);
  CHECK(rs_output(&s, t, 150, 12.7) == 12);
  CHECK(rs_output(&s, t, NAN, 255) == 0);
  CHECK(rs_output(&s, t, -1, 255) == 0);
  CHECK(rs_output(&s, t, RS_SETPOINT_MAX_C, 255) == 255);
  CHECK(rs_output(&s, t, RS_SETPOINT_MAX_C + 0.1f, 255) == 0);
}

static void reset_never_restarts(void) {
  run_at(100); t += 100; good(NAN); t += 100; good(100);
  CHECK(rs_reset(&s, t)); CHECK(s.fault == RS_FAULT_NONE && !s.running); CHECK(out(150) == 0);
  CHECK(rs_start(&s, t)); CHECK(out(150) == 255);
}
static void reset_refused_while_broken(void) {
  run_at(100); t += 100; good(NAN); CHECK(!rs_reset(&s, t)); CHECK(s.fault == RS_FAULT_IMPLAUSIBLE);
  t += 100; rs_sample(&s, t, true, 0x80, 100); CHECK(!rs_reset(&s, t));
  t += 100; good(100); t += RS_SAMPLE_MAX_AGE_MS + 1; CHECK(!rs_reset(&s, t));
}
static void reset_refused_while_hot(void) {
  run_at(180); t += 100; good(186); t += 100; good(RS_SETPOINT_MAX_C + 1); CHECK(!rs_reset(&s, t));
  t += 100; good(RS_SETPOINT_MAX_C); CHECK(rs_reset(&s, t));
}

static void parse_temperature(void) {
  float v = -1;
  CHECK(rs_parse_temp("150", &v) && v == 150);
  CHECK(rs_parse_temp("0", &v) && v == 0);
  CHECK(rs_parse_temp("99.5", &v) && fabsf(v - 99.5f) < 0.01f);
  CHECK(rs_parse_temp("170", &v) && v == RS_SETPOINT_MAX_C);
  v = 42;
  static const char *bad[] = {"", " ", "170.1", "171", "300", "-1", "+5", "abc", "12abc", "1e2", "0x50", "nan",
                              "inf", "1.2.3", ".", "5.", ".5", " 50", "50 ", "99999999999999999999", "1,5"};
  for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) { CHECK(!rs_parse_temp(bad[i], &v)); CHECK(v == 42); }
  CHECK(!rs_parse_temp(NULL, &v));
}
static void parse_duration(void) {
  uint32_t v = 1;
  CHECK(rs_parse_ms("0", &v) && v == 0);
  CHECK(rs_parse_ms("90000", &v) && v == 90000);
  CHECK(rs_parse_ms("480000", &v) && v == RS_MAX_PROFILE_MS);
  v = 42;
  static const char *bad[] = {"", "480001", "-1", "+1", "1.5", "4294967296", "4294967297", "99999999999999999999", "10s", " 1", "NaN"};
  for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) { CHECK(!rs_parse_ms(bad[i], &v)); CHECK(v == 42); }
  CHECK(!rs_parse_ms(NULL, &v));
}
static void profile_total(void) {
  CHECK(rs_profile_ok(60000, 100000, 90000));
  CHECK(rs_profile_ok(RS_MAX_PROFILE_MS, 0, 0));
  CHECK(!rs_profile_ok(RS_MAX_PROFILE_MS, 1, 0));
  CHECK(!rs_profile_ok(0, 1, RS_MAX_PROFILE_MS));
  CHECK(!rs_profile_ok(0xFFFFFFFFu, 2, 0));
  CHECK(!rs_profile_ok(0x80000000u, 0x80000000u, 0));
}
static void margins(void) {
  CHECK(RS_SETPOINT_MAX_C < RS_CUTOFF_C);
  CHECK(RS_MAX_PROFILE_MS < RS_MAX_RUN_MS);
}
static void thresholds(void) {
  /* Table 9 (RREF 400) : 0 °C donne 4000h, -20 °C 3AFCh, 250 °C 7C3Ah. */
  CHECK(rs_rtd_threshold(100, 400) == 0x4000);
  CHECK(abs((int)rs_rtd_threshold(RS_RTD_LOW_OHM, 400) - 0x3AFC) <= 2);
  CHECK(abs((int)rs_rtd_threshold(RS_RTD_HIGH_OHM, 400) - 0x7C3A) <= 2);
  CHECK((rs_rtd_threshold(RS_RTD_HIGH_OHM, 430) & 1) == 0);
}
static void every_fault_has_a_text(void) {
  for (int i = 0; i < RS_FAULT_COUNT; i++) {
    CHECK(strlen(rs_fault_code((rs_fault_t)i)) > 0); CHECK(strlen(rs_fault_text((rs_fault_t)i)) > 0);
    CHECK(!strpbrk(rs_fault_text((rs_fault_t)i), "\"\\<>&"));
    for (int j = 0; j < i; j++) CHECK(strcmp(rs_fault_code((rs_fault_t)i), rs_fault_code((rs_fault_t)j)));
  }
  CHECK(strlen(rs_fault_code((rs_fault_t)99)) > 0);
}

static void button_stops_at_once(void) {
  rs_button_t b = {0};
  CHECK(rs_button(&b, false, 100) == RS_BUTTON_NONE);
  CHECK(rs_button(&b, true, 200) == RS_BUTTON_PRESSED);
  CHECK(rs_button(&b, true, 3199) == RS_BUTTON_NONE);
  CHECK(rs_button(&b, true, 3200) == RS_BUTTON_ERASE);
  CHECK(rs_button(&b, true, 9000) == RS_BUTTON_NONE);
  CHECK(rs_button(&b, false, 9100) == RS_BUTTON_NONE);
}
static void button_short_press_acknowledges(void) {
  rs_button_t b = {0};
  rs_button(&b, true, 100); CHECK(rs_button(&b, false, 100 + RS_BUTTON_ACK_MS) == RS_BUTTON_ACK);
  CHECK(rs_button(&b, false, 1000) == RS_BUTTON_NONE);
}
static void button_glitch_does_not_acknowledge(void) {
  rs_button_t b = {0};
  CHECK(rs_button(&b, true, 100) == RS_BUTTON_PRESSED); CHECK(rs_button(&b, false, 199) == RS_BUTTON_NONE);
}

int main(void) {
  boots_off(); needs_a_sample_to_start(); needs_a_recent_sample_to_start(); does_not_heat_without_start();
  heats_when_healthy(); stop_cuts(); boot_fault_stays_locked(); every_chip_fault_bit_trips(); dead_chip_trips();
  nan_trips(); too_cold_trips(); infinite_trips(); jump_down_trips(); jump_up_trips(); cutoff_trips();
  below_cutoff_does_not_trip(); cutoff_trips_even_when_idle(); frozen_measure_trips(); late_measure_trips();
  late_measure_when_idle_is_accepted(); first_cause_is_kept(); loose_probe_trips(); falling_probe_trips();
  drop_while_heating_trips_at_once(); small_dip_is_accepted(); loose_probe_on_plateau_trips(); slow_rise_is_accepted(); plateau_is_accepted(); too_long_trips();
  start_again_does_not_extend(); clock_rollover(); output_is_bounded(); reset_never_restarts();
  reset_refused_while_broken(); reset_refused_while_hot(); parse_temperature(); parse_duration(); profile_total();
  margins(); thresholds(); every_fault_has_a_text(); button_stops_at_once(); button_short_press_acknowledges();
  button_glitch_does_not_acknowledge();
  return REPORT();
}
