/*
 * Multi-criteria smoke / CO / heat detection core. Portable C99, no
 * hardware access. Bench prototype logic: thresholds are placeholders
 * to be calibrated on the bench. Not certified (EN 14604 / UL 217 /
 * EN 50291).
 */
#ifndef DETECTOR_H
#define DETECTOR_H

#include <stdbool.h>
#include <stdint.h>

#define DET_HISTORY 64u /* ring buffer for rate-of-rise, ~1 sample/s */

typedef enum {
    DET_STARTUP = 0, /* learning clean-air baseline */
    DET_NORMAL,
    DET_PRE_ALARM,
    DET_ALARM,       /* smoke or heat */
    DET_CO_ALARM,
    DET_HUSH,
    DET_FAULT,
    DET_TEST
} det_state_t;

/* Why the detector is where it is (bit flags). */
#define DET_CAUSE_SMOKE      (1u << 0)
#define DET_CAUSE_HEAT_FIXED (1u << 1)
#define DET_CAUSE_HEAT_ROR   (1u << 2)
#define DET_CAUSE_CO         (1u << 3)
#define DET_CAUSE_NUISANCE   (1u << 4) /* steam/dust suspected, alarm held back */
#define DET_CAUSE_HARD_SMOKE (1u << 5) /* above the level nothing suppresses */

/* Fault flags */
#define DET_FAULT_STALE      (1u << 0) /* no samples */
#define DET_FAULT_DARK_RANGE (1u << 1) /* photo dark level out of range */
#define DET_FAULT_DIRTY      (1u << 2) /* baseline drifted too far */
#define DET_FAULT_AFE        (1u << 3) /* TPS8802 status fault */
#define DET_FAULT_ENV        (1u << 4) /* temp/RH sensor missing */
#define DET_FAULT_CO         (1u << 5) /* CO reading invalid */

typedef struct {
    uint32_t t_ms;
    float ir_mv;    /* LED A (IR) on minus dark, mV at AOUT_PH */
    float blue_mv;  /* LED B (blue) on minus dark, mV */
    float dark_mv;  /* LEDs off */
    bool  co_valid;
    float co_ppm;
    bool  env_valid;
    float temp_c;
    float rh_pct;
    uint8_t afe_faults; /* TPS8802 STATUS1 fault bits, 0 = OK */
} det_sample_t;

typedef struct {
    uint32_t startup_samples;     /* samples averaged for first baseline */
    float baseline_tau_s;         /* slow drift compensation time constant */
    float baseline_freeze_mv;     /* do not adapt while delta above this */
    float prealarm_mv;            /* IR delta above baseline */
    float alarm_mv;
    float hard_alarm_mv;          /* alarm regardless of nuisance checks */
    float corroborated_factor;    /* alarm_mv scale when CO/heat agree */
    float ratio_nuisance_max;     /* blue/IR below this = large particles */
    float min_delta_for_ratio_mv; /* ratio only meaningful above this */
    float rh_rise_nuisance_pct_min;
    float heat_fixed_c;
    float heat_ror_c_min;
    float ror_corroborate_c_min;
    float co_corroborate_ppm;
    float co_level_ppm[3];        /* CO alarm levels ... */
    uint32_t co_time_s[3];        /* ... and how long each must persist */
    uint32_t alarm_confirm;       /* consecutive samples to alarm */
    uint32_t clear_confirm;       /* consecutive samples to clear */
    uint32_t hush_s;
    uint32_t test_s;
    uint32_t stale_ms;
    float dark_min_mv, dark_max_mv;
    float dirty_drift_mv;
} det_config_t;

typedef struct {
    det_config_t cfg;
    det_state_t state;
    uint32_t causes;
    uint32_t faults;

    /* baseline */
    uint32_t n_startup;
    float base_ir, base_blue, base_ir_initial;
    float delta_ir, delta_blue, ratio;

    /* history for rate-of-rise */
    uint32_t hist_t[DET_HISTORY];
    float hist_temp[DET_HISTORY];
    float hist_rh[DET_HISTORY];
    uint32_t hist_n, hist_head;
    float ror_c_min, rh_rate_pct_min;

    /* CO timers (ms above each level) */
    uint32_t co_above_ms[3];

    uint32_t above_count, below_count;
    uint32_t last_sample_ms;
    bool have_sample;
    uint32_t state_since_ms;
    uint32_t hush_until_ms, test_until_ms;
    uint32_t pattern_start_ms;
} detector_t;

void det_default_config(det_config_t *cfg);
void det_init(detector_t *d, const det_config_t *cfg, uint32_t now_ms);
/* Feed one measurement cycle. */
void det_step(detector_t *d, const det_sample_t *s);
/* Call often (e.g. every 10 ms or 100 ms): timeouts, stale detection. */
void det_tick(detector_t *d, uint32_t now_ms);
/* TEST/HUSH button press (debounced by caller). */
void det_button(detector_t *d, uint32_t now_ms);
/* Horn output for this instant (temporal-3, temporal-4, fault chirp). */
bool det_horn(const detector_t *d, uint32_t now_ms);
const char *det_state_name(det_state_t s);

#endif
