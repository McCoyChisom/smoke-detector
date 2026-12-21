/*
 * Host tests: drivers against simulated chips, detector unit tests, and
 * end-to-end scenarios through the full firmware path (app -> TPS8802
 * driver -> simulated I2C/AMUX -> detector -> horn output).
 * Everything here is SIMULATION. No hardware is involved.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "detector.h"
#include "sht40.h"
#include "sim_world.h"
#include "scenarios.h"
#include "tps8802.h"

static int g_checks, g_fail;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_fail++; \
    printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)


typedef struct {
    sim_world_t w;
    app_t app;
    uint32_t now;
    uint32_t horn_ms;
    det_state_t first_alarm_state;
    uint32_t first_alarm_ms;     /* ms since start, 0 = none */
    uint32_t max_state_seen[8];  /* samples spent in each state */
} rig_t;

static void rig_init_cfg(rig_t *r, const det_config_t *dc_in)
{
    app_config_t ac;
    det_config_t dc = *dc_in;
    memset(r, 0, sizeof(*r));
    sim_world_init(&r->w);
    app_default_config(&ac);
    r->now = 1000u;
    app_init(&r->app, &ac, &dc, sim_board_io(&r->w), r->now);
}

static void rig_init(rig_t *r)
{
    det_config_t dc;
    det_default_config(&dc);
    rig_init_cfg(r, &dc);
}

static void rig_run(rig_t *r, uint32_t duration_ms, scenario_fn fn, uint32_t t0)
{
    uint32_t end = r->now + duration_ms;
    while ((int32_t)(end - r->now) > 0) {
        if (fn) fn(&r->w, r->now - t0);
        app_poll(&r->app, r->now);
        if (r->w.hben && (r->w.reg[TPS_ENABLE2] & TPS_EN2_HORN_EN)) r->horn_ms += 10u;
        r->max_state_seen[r->app.det.state]++;
        if (!r->first_alarm_ms && (r->app.det.state == DET_ALARM ||
                                   r->app.det.state == DET_CO_ALARM)) {
            r->first_alarm_ms = r->now - t0;
            r->first_alarm_state = r->app.det.state;
        }
        r->now += 10u;
    }
}

/* warm up: learn baseline in clean air */
static void rig_warm(rig_t *r) { rig_run(r, 40000u, NULL, r->now); }

/* ---------------- tests ---------------- */
static void test_sht40_crc(void)
{
    const uint8_t ex[2] = { 0xBE, 0xEF }; /* Sensirion datasheet example */
    CHECK(sht40_crc8(ex, 2) == 0x92u);
}

static void test_tps_init_registers(void)
{
    rig_t r;
    rig_init(&r);
    CHECK(r.app.tps_ok);
    CHECK(((r.w.reg[TPS_CONFIG1] >> 3) & 3u) == 3u);                /* VMCU 3.3 V */
    CHECK(r.w.reg[TPS_CONFIG2] & TPS_CFG2_HORN_SEL_3T);
    CHECK((r.w.reg[TPS_ENABLE1] & (TPS_EN1_PAMP_EN | TPS_EN1_PGAIN_EN | TPS_EN1_LEDLDO_EN |
                                   TPS_EN1_BST_EN)) ==
          (TPS_EN1_PAMP_EN | TPS_EN1_PGAIN_EN | TPS_EN1_LEDLDO_EN | TPS_EN1_BST_EN));
    CHECK(r.w.reg[TPS_ENABLE2] & TPS_EN2_LEDPIN_EN);
    CHECK(!(r.w.reg[TPS_ENABLE2] & TPS_EN2_HORN_EN));                 /* horn off at boot */
    CHECK(r.w.reg[TPS_CO] & TPS_CO_COAMP_EN);
    CHECK(r.w.reg[TPS_LED_DAC_A] == 0x40u && r.w.reg[TPS_LED_DAC_B] == 0x40u);
    CHECK((r.w.reg[TPS_PH_CTRL] & 3u) == 1u);
    CHECK(((r.w.reg[TPS_GPIO_AMUX] & TPS_AMUX_MASK) >> TPS_AMUX_SHIFT) == TPS_AMUX_AOUT_PH);
    CHECK(r.w.reg[TPS_VBOOST] == 0xF2u);                               /* untouched */
}

static void test_measure_uses_both_leds(void)
{
    rig_t r;
    det_sample_t s;
    rig_init(&r);
    r.w.noise_mv = 0.0f;
    app_measure(&r.app, r.now, &s);
    CHECK(r.w.led_pulses_a == 1u && r.w.led_pulses_b == 1u);
    CHECK(fabsf(s.dark_mv - 5.0f) < 0.01f);
    CHECK(fabsf(s.ir_mv - 50.0f) < 0.01f);
    CHECK(fabsf(s.blue_mv - 45.0f) < 0.01f);
    CHECK(s.afe_faults == 0u);
}

static void test_clean_air_hour(void)
{
    rig_t r;
    rig_init(&r);
    rig_warm(&r);
    CHECK(r.app.det.state == DET_NORMAL);
    rig_run(&r, 3600000u, NULL, r.now);
    CHECK(r.first_alarm_ms == 0u);
    CHECK(r.app.det.state == DET_NORMAL);
    CHECK(r.horn_ms == 0u);
    CHECK(r.app.det.faults == 0u);
}

static void test_scenario_alarm(const char *name, scenario_fn fn, uint32_t dur,
                                det_state_t want, uint32_t latest_ms)
{
    rig_t r;
    rig_init(&r);
    rig_warm(&r);
    rig_run(&r, dur, fn, r.now);
    printf("    %-14s first alarm at %6.1f s (%s)\n", name,
           r.first_alarm_ms / 1000.0, r.first_alarm_ms ? det_state_name(r.first_alarm_state) : "none");
    CHECK(r.first_alarm_ms != 0u);
    CHECK(r.first_alarm_state == want);
    CHECK(r.first_alarm_ms <= latest_ms);
    CHECK(r.horn_ms > 0u);
}

static void test_scenario_no_alarm(const char *name, scenario_fn fn, uint32_t dur)
{
    rig_t r;
    rig_init(&r);
    rig_warm(&r);
    rig_run(&r, dur, fn, r.now);
    printf("    %-14s first alarm: %s, pre-alarm samples %lu\n", name,
           r.first_alarm_ms ? "YES" : "none", (unsigned long)r.max_state_seen[DET_PRE_ALARM]);
    CHECK(r.first_alarm_ms == 0u);
    CHECK(r.horn_ms == 0u);
}

static void test_co_timing(void)
{
    rig_t r;
    rig_init(&r);
    rig_warm(&r);
    rig_run(&r, 9u * 60000u, sc_co_leak, r.now);   /* 150 ppm, 9 min */
    CHECK(r.first_alarm_ms == 0u);                  /* 100 ppm level needs 10 min */
    rig_run(&r, 2u * 60000u, sc_co_leak, r.now - 9u * 60000u);
    CHECK(r.app.det.state == DET_CO_ALARM);
    app_button(&r.app, r.now);                      /* CO not hushable */
    rig_run(&r, 1000u, sc_co_leak, 0);
    CHECK(r.app.det.state == DET_CO_ALARM);
}

static void test_hush_light_smoke(void)
{
    rig_t r;
    uint32_t t0;
    rig_init(&r);
    rig_warm(&r);
    t0 = r.now;
    rig_run(&r, 30000u, sc_light_smoke, t0);
    CHECK(r.app.det.state == DET_ALARM);
    app_button(&r.app, r.now);
    CHECK(r.app.det.state == DET_HUSH);
    r.horn_ms = 0;
    rig_run(&r, 5u * 60000u, sc_light_smoke, t0);
    CHECK(r.app.det.state == DET_HUSH);
    CHECK(r.horn_ms == 0u);
    rig_run(&r, 6u * 60000u, sc_light_smoke, t0);  /* hush expired, smoke still there */
    CHECK(r.app.det.state == DET_ALARM);
}

static void test_hush_refused_heavy(void)
{
    rig_t r;
    uint32_t t0;
    rig_init(&r);
    rig_warm(&r);
    t0 = r.now;
    rig_run(&r, 30000u, sc_heavy_smoke, t0);
    CHECK(r.app.det.state == DET_ALARM);
    CHECK(r.app.det.causes & DET_CAUSE_HARD_SMOKE);
    app_button(&r.app, r.now);
    CHECK(r.app.det.state == DET_ALARM);
}

static void test_alarm_clears(void)
{
    rig_t r;
    uint32_t t0;
    rig_init(&r);
    rig_warm(&r);
    t0 = r.now;
    rig_run(&r, 30000u, sc_light_smoke, t0);
    CHECK(r.app.det.state == DET_ALARM);
    rig_run(&r, 30000u, NULL, t0);                  /* smoke gone */
    r.w.smoke_small = 0;
    rig_run(&r, 30000u, NULL, t0);
    CHECK(r.app.det.state == DET_NORMAL);
}

static void test_button_self_test(void)
{
    rig_t r;
    rig_init(&r);
    rig_warm(&r);
    app_button(&r.app, r.now);
    CHECK(r.app.det.state == DET_TEST);
    rig_run(&r, 4000u, NULL, r.now);
    /* temporal-3: 1.5 s on in a 4 s period, measured in 10 ms steps */
    CHECK(r.horn_ms >= 1400u && r.horn_ms <= 1600u);
    rig_run(&r, 2000u, NULL, r.now);
    CHECK(r.app.det.state == DET_NORMAL);
}

static void test_horn_patterns(void)
{
    detector_t d;
    det_config_t c;
    uint32_t t, on = 0;
    det_default_config(&c);
    det_init(&d, &c, 0);
    d.state = DET_CO_ALARM; d.pattern_start_ms = 0;
    for (t = 0; t < 5800u; t++) on += det_horn(&d, t);
    CHECK(on == 400u);                               /* temporal-4: 4 x 100 ms */
    d.state = DET_ALARM; on = 0;
    for (t = 0; t < 4000u; t++) on += det_horn(&d, t);
    CHECK(on == 1500u);                              /* temporal-3: 3 x 500 ms */
    d.state = DET_NORMAL; on = 0;
    for (t = 0; t < 4000u; t++) on += det_horn(&d, t);
    CHECK(on == 0u);
}

static void test_afe_missing(void)
{
    rig_t r;
    rig_init(&r);
    rig_warm(&r);
    r.w.tps_absent = true;
    rig_run(&r, 45000u, NULL, r.now);
    CHECK(r.app.det.state == DET_FAULT);
    CHECK(r.app.det.faults & DET_FAULT_AFE);
    CHECK(r.app.det.faults & DET_FAULT_DARK_RANGE);
    /* chirp needs HORN_EN, which cannot be written while the AFE is gone:
     * on real hardware the TPS8802 drives the horn, so a dead AFE means no
     * sound. This is reported as a limitation, see README. */
    r.w.tps_absent = false;
    rig_run(&r, 5000u, NULL, r.now);
    CHECK(r.app.tps_ok);
    CHECK(r.app.det.state == DET_NORMAL);
}

static void test_afe_missing_at_boot(void)
{
    rig_t r;
    app_config_t ac;
    det_config_t dc;
    memset(&r, 0, sizeof r);
    sim_world_init(&r.w);
    r.w.tps_absent = true;                         /* boot with no TPS8802 */
    app_default_config(&ac);
    det_default_config(&dc);
    r.now = 1000u;
    CHECK(app_init(&r.app, &ac, &dc, sim_board_io(&r.w), r.now) != 0);
    rig_run(&r, 40000u, NULL, r.now);
    CHECK(r.app.det.state == DET_FAULT);           /* not stuck in STARTUP */
    CHECK(r.app.det.n_startup == 0u);              /* no baseline learned */
    r.w.tps_absent = false;                        /* EVM plugged in */
    rig_run(&r, 5000u, NULL, r.now);
    CHECK(r.app.det.state == DET_STARTUP);
    rig_run(&r, 40000u, NULL, r.now);
    CHECK(r.app.det.state == DET_NORMAL);
    CHECK(fabsf(r.app.det.base_ir - 50.0f) < 2.0f);
}

static void test_env_missing_still_detects(void)
{
    rig_t r;
    rig_init(&r);
    r.w.sht_absent = true;
    rig_warm(&r);
    CHECK(r.app.det.state == DET_NORMAL);
    CHECK(r.app.det.faults & DET_FAULT_ENV);
    rig_run(&r, 30000u, sc_light_smoke, r.now);
    CHECK(r.app.det.state == DET_ALARM);
}

static void test_sht_bad_crc(void)
{
    rig_t r;
    rig_init(&r);
    r.w.sht_bad_crc = true;
    rig_warm(&r);
    CHECK(r.app.det.faults & DET_FAULT_ENV);
}

static void test_stale(void)
{
    detector_t d;
    det_config_t c;
    det_sample_t s;
    uint32_t i;
    det_default_config(&c);
    det_init(&d, &c, 0);
    memset(&s, 0, sizeof s);
    s.dark_mv = 5; s.ir_mv = 50; s.blue_mv = 45; s.env_valid = true; s.temp_c = 21;
    s.rh_pct = 40; s.co_valid = true;
    for (i = 0; i < 40u; i++) { s.t_ms = i * 1000u; det_step(&d, &s); det_tick(&d, s.t_ms); }
    CHECK(d.state == DET_NORMAL);
    det_tick(&d, 39000u + 6000u);
    CHECK(d.state == DET_FAULT);
    CHECK(d.faults & DET_FAULT_STALE);
}

static void test_dirty_chamber(void)
{
    /* Time-compressed: real dust build-up takes months. Baseline time
     * constant 10 min, dirt +100 mV over 6 h, same ratio as real life. */
    rig_t r;
    det_config_t dc;
    det_default_config(&dc);
    dc.baseline_tau_s = 600.0f;
    rig_init_cfg(&r, &dc);
    rig_warm(&r);
    rig_run(&r, 6u * 3600000u, sc_dirt, r.now);
    CHECK(r.first_alarm_ms == 0u);                   /* drift absorbed, no alarm */
    CHECK(r.app.det.faults & DET_FAULT_DIRTY);
    CHECK(r.app.det.state == DET_FAULT);
}

int main(void)
{
    printf("Smoke detector firmware tests (SIMULATION ONLY)\n");
    printf("  drivers\n");
    test_sht40_crc();
    test_tps_init_registers();
    test_measure_uses_both_leds();
    printf("  detector\n");
    test_horn_patterns();
    test_stale();
    printf("  scenarios (full firmware path on simulated hardware)\n");
    test_clean_air_hour();
    test_scenario_alarm("smouldering", sc_smoulder, 900000u, DET_ALARM, 600000u);
    test_scenario_alarm("flaming", sc_flaming, 180000u, DET_ALARM, 60000u);
    test_scenario_alarm("dense steam", sc_dense_steam, 120000u, DET_ALARM, 90000u);
    test_scenario_alarm("heat only", sc_heat_only, 240000u, DET_ALARM, 120000u);
    test_scenario_no_alarm("shower steam", sc_steam, 600000u);
    test_scenario_no_alarm("dust puff", sc_dust, 180000u);
    test_co_timing();
    test_hush_light_smoke();
    test_hush_refused_heavy();
    test_alarm_clears();
    test_button_self_test();
    printf("  faults\n");
    test_afe_missing();
    test_afe_missing_at_boot();
    test_env_missing_still_detects();
    test_sht_bad_crc();
    test_dirty_chamber();

    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
