/*
 * Portable application: measurement cycle + detector + outputs.
 * The board layer (TM4C1294, or the simulator) supplies board_io_t.
 */
#ifndef APP_H
#define APP_H

#include <stdbool.h>
#include <stdint.h>
#include "detector.h"
#include "tps8802.h"

typedef struct {
    const i2c_bus_t *i2c;
    /* Sample the AMUX_BUF line in mV. With pulse_led=true the board
     * raises LEDEN, waits the settle time, samples, then drops LEDEN. */
    int (*amux_sample_mv)(void *ctx, bool pulse_led, float *mv);
    void (*set_hben)(void *ctx, bool on);      /* horn enable pin */
    void (*set_status_led)(void *ctx, bool on);
    void (*log)(void *ctx, const char *line);
    void *ctx;
} board_io_t;

typedef struct {
    /* CO conversion: ppm = (COO_mV - co_zero_mv) / co_mv_per_ppm.
     * mV/ppm = sensor nA/ppm * gain resistor (MOhm). Placeholders until
     * the real CO cell and COGAIN are chosen. */
    float co_zero_mv;
    float co_mv_per_ppm;
    float co_max_ppm;
    uint32_t sample_period_ms;
    uint8_t tps_addr;
} app_config_t;

typedef struct {
    app_config_t cfg;
    const board_io_t *io;
    tps8802_t tps;
    detector_t det;
    bool tps_ok;
    bool sht_started;
    uint32_t next_sample_ms;
    uint32_t log_count;
    det_state_t last_logged_state;
    bool horn_on;
    det_sample_t last;
} app_t;

void app_default_config(app_config_t *cfg);
/* Returns 0 if the TPS8802 answered and was configured. */
int app_init(app_t *a, const app_config_t *cfg, const det_config_t *dcfg,
             const board_io_t *io, uint32_t now_ms);
/* Call every ~10 ms. */
void app_poll(app_t *a, uint32_t now_ms);
/* Debounced button press. */
void app_button(app_t *a, uint32_t now_ms);
/* One measurement cycle (exposed for tests). */
int app_measure(app_t *a, uint32_t now_ms, det_sample_t *out);

#endif
