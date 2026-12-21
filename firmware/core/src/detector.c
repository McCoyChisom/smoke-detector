#include "detector.h"

#include <stddef.h>
#include <string.h>

void det_default_config(det_config_t *c)
{
    /* All values are bench starting points, NOT calibrated thresholds. */
    c->startup_samples = 30;
    c->baseline_tau_s = 6.0f * 3600.0f;
    c->baseline_freeze_mv = 8.0f;
    c->prealarm_mv = 20.0f;
    c->alarm_mv = 40.0f;
    c->hard_alarm_mv = 120.0f;
    c->corroborated_factor = 0.6f;
    c->ratio_nuisance_max = 1.2f;
    c->min_delta_for_ratio_mv = 10.0f;
    c->rh_rise_nuisance_pct_min = 10.0f;
    c->heat_fixed_c = 57.0f;
    c->heat_ror_c_min = 8.0f;
    c->ror_corroborate_c_min = 3.0f;
    c->co_corroborate_ppm = 30.0f;
    c->co_level_ppm[0] = 50.0f;  c->co_time_s[0] = 60u * 60u;
    c->co_level_ppm[1] = 100.0f; c->co_time_s[1] = 10u * 60u;
    c->co_level_ppm[2] = 300.0f; c->co_time_s[2] = 60u;
    c->alarm_confirm = 3;
    c->clear_confirm = 10;
    c->hush_s = 10u * 60u;
    c->test_s = 5u;
    c->stale_ms = 5000u;
    c->dark_min_mv = 1.0f;
    c->dark_max_mv = 400.0f;
    c->dirty_drift_mv = 60.0f;
}

const char *det_state_name(det_state_t s)
{
    switch (s) {
    case DET_STARTUP:   return "STARTUP";
    case DET_NORMAL:    return "NORMAL";
    case DET_PRE_ALARM: return "PRE_ALARM";
    case DET_ALARM:     return "ALARM";
    case DET_CO_ALARM:  return "CO_ALARM";
    case DET_HUSH:      return "HUSH";
    case DET_FAULT:     return "FAULT";
    case DET_TEST:      return "TEST";
    }
    return "?";
}

static void set_state(detector_t *d, det_state_t s, uint32_t now)
{
    if (d->state != s) {
        d->state = s;
        d->state_since_ms = now;
        d->pattern_start_ms = now;
    }
}

void det_init(detector_t *d, const det_config_t *cfg, uint32_t now_ms)
{
    memset(d, 0, sizeof(*d));
    d->cfg = *cfg;
    d->state = DET_STARTUP;
    d->state_since_ms = now_ms;
    d->pattern_start_ms = now_ms;
    d->last_sample_ms = now_ms;
}

/* Rate over the oldest history entry that is at most 60 s old. */
static void update_rates(detector_t *d, const det_sample_t *s)
{
    uint32_t i, idx, best = DET_HISTORY;
    d->hist_t[d->hist_head] = s->t_ms;
    d->hist_temp[d->hist_head] = s->temp_c;
    d->hist_rh[d->hist_head] = s->rh_pct;
    d->hist_head = (d->hist_head + 1u) % DET_HISTORY;
    if (d->hist_n < DET_HISTORY) d->hist_n++;

    d->ror_c_min = 0.0f;
    d->rh_rate_pct_min = 0.0f;
    for (i = 0; i < d->hist_n; i++) {
        idx = (d->hist_head + DET_HISTORY - d->hist_n + i) % DET_HISTORY;
        if (s->t_ms - d->hist_t[idx] <= 60000u) { best = idx; break; }
    }
    if (best != DET_HISTORY) {
        uint32_t dt = s->t_ms - d->hist_t[best];
        if (dt >= 20000u) { /* need at least 20 s of data */
            float minutes = (float)dt / 60000.0f;
            d->ror_c_min = (s->temp_c - d->hist_temp[best]) / minutes;
            d->rh_rate_pct_min = (s->rh_pct - d->hist_rh[best]) / minutes;
        }
    }
}

static bool co_alarm_check(detector_t *d, const det_sample_t *s, uint32_t dt_ms)
{
    bool alarm = false;
    uint32_t i;
    for (i = 0; i < 3u; i++) {
        if (s->co_valid && s->co_ppm >= d->cfg.co_level_ppm[i]) {
            d->co_above_ms[i] += dt_ms;
            if (d->co_above_ms[i] >= d->cfg.co_time_s[i] * 1000u) alarm = true;
        } else {
            d->co_above_ms[i] = 0;
        }
    }
    return alarm;
}

void det_step(detector_t *d, const det_sample_t *s)
{
    const det_config_t *c = &d->cfg;
    uint32_t now = s->t_ms;
    uint32_t dt_ms = d->have_sample ? (now - d->last_sample_ms) : 0u;
    float alarm_thr;
    bool smoke_alarm, smoke_pre, heat_alarm, co_alarm, nuisance, hard, corroborated;

    d->have_sample = true;
    d->last_sample_ms = now;
    d->faults &= ~(uint32_t)DET_FAULT_STALE;

    /* ---- supervision ---- */
    d->faults &= ~(uint32_t)(DET_FAULT_DARK_RANGE | DET_FAULT_AFE | DET_FAULT_ENV | DET_FAULT_CO);
    if (s->dark_mv < c->dark_min_mv || s->dark_mv > c->dark_max_mv) d->faults |= DET_FAULT_DARK_RANGE;
    if (s->afe_faults != 0u) d->faults |= DET_FAULT_AFE;
    if (!s->env_valid) d->faults |= DET_FAULT_ENV;
    if (!s->co_valid) d->faults |= DET_FAULT_CO;

    if (s->env_valid) update_rates(d, s);

    /* ---- baseline learning ---- */
    if (d->n_startup < c->startup_samples) {
        if (d->state == DET_TEST) return;
        if (d->faults & (DET_FAULT_DARK_RANGE | DET_FAULT_AFE)) {
            /* No usable photo signal: do not learn a baseline from it. */
            d->n_startup = 0;
            d->base_ir = 0.0f;
            d->base_blue = 0.0f;
            set_state(d, DET_FAULT, now);
            return;
        }
        set_state(d, DET_STARTUP, now);
        d->n_startup++;
        d->base_ir += (s->ir_mv - d->base_ir) / (float)d->n_startup;
        d->base_blue += (s->blue_mv - d->base_blue) / (float)d->n_startup;
        if (d->n_startup >= c->startup_samples) {
            d->base_ir_initial = d->base_ir;
            set_state(d, DET_NORMAL, now);
        }
        return;
    }

    d->delta_ir = s->ir_mv - d->base_ir;
    d->delta_blue = s->blue_mv - d->base_blue;
    d->ratio = (d->delta_ir >= c->min_delta_for_ratio_mv)
                   ? d->delta_blue / d->delta_ir : 0.0f;

    /* Slow drift compensation only in clean air. */
    if (d->delta_ir < c->baseline_freeze_mv && dt_ms > 0u) {
        float a = ((float)dt_ms / 1000.0f) / c->baseline_tau_s;
        if (a > 1.0f) a = 1.0f;
        d->base_ir += a * (s->ir_mv - d->base_ir);
        d->base_blue += a * (s->blue_mv - d->base_blue);
    }
    if (d->base_ir - d->base_ir_initial > c->dirty_drift_mv) d->faults |= DET_FAULT_DIRTY;
    else d->faults &= ~(uint32_t)DET_FAULT_DIRTY;

    /* ---- criteria ---- */
    corroborated = (s->co_valid && s->co_ppm >= c->co_corroborate_ppm) ||
                   (s->env_valid && d->ror_c_min >= c->ror_corroborate_c_min);
    alarm_thr = corroborated ? c->alarm_mv * c->corroborated_factor : c->alarm_mv;

    nuisance = false;
    if (d->delta_ir >= c->min_delta_for_ratio_mv && d->ratio < c->ratio_nuisance_max) nuisance = true;
    if (s->env_valid && d->rh_rate_pct_min >= c->rh_rise_nuisance_pct_min) nuisance = true;
    if (corroborated) nuisance = false; /* CO or heat says fire: trust it */

    hard = d->delta_ir >= c->hard_alarm_mv;
    smoke_alarm = hard || (d->delta_ir >= alarm_thr && !nuisance);
    smoke_pre = d->delta_ir >= c->prealarm_mv;
    heat_alarm = s->env_valid && (s->temp_c >= c->heat_fixed_c || d->ror_c_min >= c->heat_ror_c_min);
    co_alarm = co_alarm_check(d, s, dt_ms);

    d->causes = 0;
    if (smoke_alarm) d->causes |= DET_CAUSE_SMOKE;
    if (hard) d->causes |= DET_CAUSE_HARD_SMOKE;
    if (nuisance && smoke_pre) d->causes |= DET_CAUSE_NUISANCE;
    if (s->env_valid && s->temp_c >= c->heat_fixed_c) d->causes |= DET_CAUSE_HEAT_FIXED;
    if (s->env_valid && d->ror_c_min >= c->heat_ror_c_min) d->causes |= DET_CAUSE_HEAT_ROR;
    if (co_alarm) d->causes |= DET_CAUSE_CO;

    if (smoke_alarm || heat_alarm) { d->above_count++; d->below_count = 0; }
    else if (!smoke_pre) { d->below_count++; d->above_count = 0; }
    else { d->above_count = 0; d->below_count = 0; }

    /* ---- state machine ---- */
    switch (d->state) {
    case DET_TEST:
        return; /* det_tick ends the test */
    case DET_HUSH:
        if (hard || heat_alarm || co_alarm) break; /* hush cannot hold these */
        return;
    default:
        break;
    }

    if ((smoke_alarm || heat_alarm) &&
        (d->above_count >= c->alarm_confirm || d->state == DET_ALARM || hard)) {
        set_state(d, DET_ALARM, now);
    } else if (co_alarm) {
        set_state(d, DET_CO_ALARM, now);
    } else if (d->state == DET_ALARM && d->below_count < c->clear_confirm) {
        /* hold alarm until clear for clear_confirm samples */
    } else if (smoke_pre) {
        set_state(d, DET_PRE_ALARM, now);
    } else if (d->faults & ~(uint32_t)(DET_FAULT_ENV | DET_FAULT_CO)) {
        /* Missing env/CO sensors degrade features but smoke still works:
         * they are reported, not a FAULT state. */
        set_state(d, DET_FAULT, now);
    } else {
        set_state(d, DET_NORMAL, now);
    }
}

void det_tick(detector_t *d, uint32_t now_ms)
{
    if (d->have_sample && now_ms - d->last_sample_ms > d->cfg.stale_ms) {
        d->faults |= DET_FAULT_STALE;
        if (d->state == DET_NORMAL || d->state == DET_PRE_ALARM || d->state == DET_STARTUP) {
            set_state(d, DET_FAULT, now_ms);
        }
    }
    if (d->state == DET_HUSH && (int32_t)(now_ms - d->hush_until_ms) >= 0) {
        set_state(d, DET_NORMAL, now_ms); /* re-evaluated on next sample */
    }
    if (d->state == DET_TEST && (int32_t)(now_ms - d->test_until_ms) >= 0) {
        set_state(d, d->n_startup >= d->cfg.startup_samples ? DET_NORMAL : DET_STARTUP, now_ms);
    }
}

void det_button(detector_t *d, uint32_t now_ms)
{
    switch (d->state) {
    case DET_ALARM:
        if (!(d->causes & (DET_CAUSE_HARD_SMOKE | DET_CAUSE_HEAT_FIXED |
                           DET_CAUSE_HEAT_ROR | DET_CAUSE_CO))) {
            d->hush_until_ms = now_ms + d->cfg.hush_s * 1000u;
            set_state(d, DET_HUSH, now_ms);
        }
        break;
    case DET_CO_ALARM:
        break; /* CO alarm is not hushable in this prototype */
    case DET_NORMAL:
    case DET_FAULT:
    case DET_PRE_ALARM:
    case DET_STARTUP:
        d->test_until_ms = now_ms + d->cfg.test_s * 1000u;
        set_state(d, DET_TEST, now_ms);
        break;
    default:
        break;
    }
}

/* ISO 8201 temporal-3: (0.5 on, 0.5 off) x3, 1.5 s off; period 4 s. */
static bool temporal3(uint32_t t)
{
    t %= 4000u;
    return t < 2500u && (t % 1000u) < 500u;
}

/* Temporal-4 for CO: (0.1 on, 0.1 off) x4, 5 s off; period 5.8 s. */
static bool temporal4(uint32_t t)
{
    t %= 5800u;
    return t < 800u && (t % 200u) < 100u;
}

bool det_horn(const detector_t *d, uint32_t now_ms)
{
    uint32_t t = now_ms - d->pattern_start_ms;
    switch (d->state) {
    case DET_ALARM:
    case DET_TEST:
        return temporal3(t);
    case DET_CO_ALARM:
        return temporal4(t);
    case DET_FAULT:
        return (t % 40000u) < 50u; /* short chirp every 40 s */
    default:
        return false;
    }
}
