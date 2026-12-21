#include "app.h"

#include <stdio.h>
#include <string.h>
#include "sht40.h"

void app_default_config(app_config_t *c)
{
    c->co_zero_mv = 0.0f;      /* no PREF offset assumed */
    c->co_mv_per_ppm = 1.0f;   /* placeholder: depends on cell + COGAIN */
    c->co_max_ppm = 2000.0f;
    c->sample_period_ms = 1000u;
    c->tps_addr = TPS8802_ADDR_CSEL_VMCU;
}

static void logf_line(app_t *a, const char *s)
{
    if (a->io->log) a->io->log(a->io->ctx, s);
}

int app_init(app_t *a, const app_config_t *cfg, const det_config_t *dcfg,
             const board_io_t *io, uint32_t now_ms)
{
    tps8802_cfg_t tcfg;
    memset(a, 0, sizeof(*a));
    a->cfg = *cfg;
    a->io = io;
    det_init(&a->det, dcfg, now_ms);
    io->set_hben(io->ctx, false);
    tps8802_default_cfg(&tcfg);
    a->tps_ok = tps8802_init(&a->tps, io->i2c, cfg->tps_addr, &tcfg) == 0;
    a->next_sample_ms = now_ms;
    a->last_logged_state = a->det.state;
    logf_line(a, a->tps_ok ? "init: TPS8802 OK" : "init: TPS8802 not responding");
    return a->tps_ok ? 0 : -1;
}

int app_measure(app_t *a, uint32_t now_ms, det_sample_t *s)
{
    const board_io_t *io = a->io;
    float dark = 0.0f, ir = 0.0f, blue = 0.0f, coo = 0.0f;
    uint8_t afe_faults = 0;
    int rc = 0;

    memset(s, 0, sizeof(*s));
    s->t_ms = now_ms;

    if (!a->tps_ok) {
        tps8802_cfg_t tcfg;
        tps8802_default_cfg(&tcfg);
        a->tps_ok = tps8802_init(&a->tps, io->i2c, a->cfg.tps_addr, &tcfg) == 0;
    }
    if (a->tps_ok) {
        rc |= tps8802_set_amux(&a->tps, TPS_AMUX_AOUT_PH);
        rc |= io->amux_sample_mv(io->ctx, false, &dark);
        rc |= tps8802_select_led(&a->tps, TPS_LED_A);   /* IR */
        rc |= io->amux_sample_mv(io->ctx, true, &ir);
        rc |= tps8802_select_led(&a->tps, TPS_LED_B);   /* blue */
        rc |= io->amux_sample_mv(io->ctx, true, &blue);
        rc |= tps8802_set_amux(&a->tps, TPS_AMUX_COO);
        rc |= io->amux_sample_mv(io->ctx, false, &coo);
        rc |= tps8802_set_amux(&a->tps, TPS_AMUX_AOUT_PH);
        rc |= tps8802_poll_status(&a->tps, &afe_faults);
        if (rc != 0) a->tps_ok = false;
    }
    if (!a->tps_ok) {
        afe_faults = 0xFFu;
        dark = -1.0f; /* forces DARK_RANGE fault */
    }
    s->dark_mv = dark;
    s->ir_mv = ir - dark;
    s->blue_mv = blue - dark;
    s->afe_faults = afe_faults;
    s->co_ppm = (coo - a->cfg.co_zero_mv) / a->cfg.co_mv_per_ppm;
    s->co_valid = a->tps_ok && s->co_ppm > -20.0f && s->co_ppm < a->cfg.co_max_ppm;
    if (s->co_ppm < 0.0f) s->co_ppm = 0.0f;

    /* SHT40 was started at the end of the previous cycle (>= 10 ms ago). */
    s->env_valid = a->sht_started &&
                   sht40_read(io->i2c, &s->temp_c, &s->rh_pct) == 0;
    a->sht_started = sht40_start(io->i2c) == 0;
    return a->tps_ok ? 0 : -1;
}

void app_button(app_t *a, uint32_t now_ms)
{
    det_button(&a->det, now_ms);
}

void app_poll(app_t *a, uint32_t now_ms)
{
    char line[160];
    bool horn;

    if ((int32_t)(now_ms - a->next_sample_ms) >= 0) {
        a->next_sample_ms += a->cfg.sample_period_ms;
        app_measure(a, now_ms, &a->last);
        det_step(&a->det, &a->last);
        if (a->det.state != a->last_logged_state || (a->log_count++ % 10u) == 0u) {
            snprintf(line, sizeof line,
                     "t=%lu state=%s dIR=%.1f dBlue=%.1f ratio=%.2f CO=%.0f T=%.1f RH=%.1f ror=%.1f causes=0x%02lx faults=0x%02lx",
                     (unsigned long)now_ms, det_state_name(a->det.state),
                     (double)a->det.delta_ir, (double)a->det.delta_blue,
                     (double)a->det.ratio, (double)a->last.co_ppm,
                     (double)a->last.temp_c, (double)a->last.rh_pct,
                     (double)a->det.ror_c_min,
                     (unsigned long)a->det.causes, (unsigned long)a->det.faults);
            logf_line(a, line);
            a->last_logged_state = a->det.state;
        }
    }
    det_tick(&a->det, now_ms);

    /* HORN_EN register bit is set while a sounding state is active; the
     * HBEN pin then plays the pattern (datasheet: both must be high). */
    {
        bool sounding = a->det.state == DET_ALARM || a->det.state == DET_CO_ALARM ||
                        a->det.state == DET_TEST || a->det.state == DET_FAULT;
        if (a->tps_ok) (void)tps8802_horn_enable(&a->tps, sounding);
    }
    horn = det_horn(&a->det, now_ms);
    if (horn != a->horn_on) {
        a->io->set_hben(a->io->ctx, horn);
        a->horn_on = horn;
    }
    a->io->set_status_led(a->io->ctx,
                          a->det.state == DET_NORMAL ? ((now_ms % 10000u) < 50u)
                                                     : ((now_ms % 500u) < 250u));
}
