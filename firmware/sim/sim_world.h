/* Simulated hardware: TPS8802 register file on a fake I2C bus, SHT40,
 * and a simple physical model of the smoke chamber and room. */
#ifndef SIM_WORLD_H
#define SIM_WORLD_H

#include <stdbool.h>
#include <stdint.h>
#include "app.h"

typedef struct {
    /* room / chamber state set by the scenario */
    float smoke_small;   /* small-particle density (smoke), arbitrary units */
    float large;         /* large particles (steam, dust) */
    float co_ppm;
    float temp_c;
    float rh_pct;
    float chamber_dirt;  /* slow baseline rise, mV */

    /* fault injection */
    bool tps_absent;
    bool sht_absent;
    bool sht_bad_crc;

    /* TPS8802 model */
    uint8_t reg[0x13];
    uint32_t tps_writes;
    /* SHT40 model */
    bool sht_measuring;

    /* outputs observed */
    bool hben;
    bool led;
    uint32_t horn_on_ms;   /* time HBEN was high (with HORN_EN set) */
    uint32_t led_pulses_a, led_pulses_b;

    uint32_t rng;
    float noise_mv;
} sim_world_t;

void sim_world_init(sim_world_t *w);
const board_io_t *sim_board_io(sim_world_t *w);
extern bool sim_log_enabled;

#endif
