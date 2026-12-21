#include "sim_world.h"

#include <stdio.h>
#include <string.h>
#include "sht40.h"

bool sim_log_enabled = false;

/* Model constants (mV at AOUT_PH). */
#define BASE_IR   50.0f
#define BASE_BLUE 45.0f
#define DARK_MV    5.0f
#define K_SMALL_IR   1.0f  /* small particles: blue scatters ~2x IR */
#define K_SMALL_BLUE 2.0f
#define K_LARGE_IR   1.0f  /* large particles: about equal */
#define K_LARGE_BLUE 1.0f

static const uint8_t tps_reset[0x13] = {
    0x00, 0x00, 0x00, 0x00, 0x20, 0x02, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xF2, 0x00, 0x00, 0x00, 0x00
};

static float noise(sim_world_t *w)
{
    /* LCG, triangular noise in [-noise, +noise] */
    float a, b;
    w->rng = w->rng * 1664525u + 1013904223u;
    a = (float)(w->rng >> 8) / 16777216.0f;
    w->rng = w->rng * 1664525u + 1013904223u;
    b = (float)(w->rng >> 8) / 16777216.0f;
    return (a + b - 1.0f) * w->noise_mv;
}

void sim_world_init(sim_world_t *w)
{
    memset(w, 0, sizeof(*w));
    memcpy(w->reg, tps_reset, sizeof tps_reset);
    w->temp_c = 21.0f;
    w->rh_pct = 40.0f;
    w->rng = 12345u;
    w->noise_mv = 1.0f;
}

static int i2c_write(void *ctx, uint8_t addr, const uint8_t *buf, uint16_t len)
{
    sim_world_t *w = ctx;
    if (addr == TPS8802_ADDR_CSEL_VMCU) {
        if (w->tps_absent || len != 2 || buf[0] > 0x12u) return -1;
        if (buf[0] == TPS_CONTROL && (buf[1] & TPS_CTL_SOFTRESET)) {
            memcpy(w->reg, tps_reset, sizeof tps_reset);
            return 0;
        }
        if (buf[0] == TPS_REVID || buf[0] == TPS_STATUS1 || buf[0] == TPS_STATUS2) return -1;
        w->reg[buf[0]] = buf[1];
        w->tps_writes++;
        return 0;
    }
    if (addr == SHT40_ADDR) {
        if (w->sht_absent || len != 1 || buf[0] != SHT40_CMD_MEASURE_HIGH) return -1;
        w->sht_measuring = true;
        return 0;
    }
    return -1; /* NACK */
}

static void put16(uint8_t *p, float v)
{
    uint16_t raw;
    if (v < 0.0f) v = 0.0f;
    if (v > 65535.0f) v = 65535.0f;
    raw = (uint16_t)(v + 0.5f);
    p[0] = (uint8_t)(raw >> 8);
    p[1] = (uint8_t)raw;
    p[2] = sht40_crc8(p, 2);
}

static int i2c_write_read(void *ctx, uint8_t addr, const uint8_t *wbuf, uint16_t wlen,
                          uint8_t *rbuf, uint16_t rlen)
{
    sim_world_t *w = ctx;
    if (addr == TPS8802_ADDR_CSEL_VMCU) {
        if (w->tps_absent || wlen != 1 || rlen != 1 || wbuf[0] > 0x12u) return -1;
        rbuf[0] = w->reg[wbuf[0]];
        if (wbuf[0] == TPS_STATUS1) w->reg[TPS_STATUS1] = 0; /* read-to-clear */
        return 0;
    }
    if (addr == SHT40_ADDR) {
        if (w->sht_absent || wlen != 0 || rlen != 6 || !w->sht_measuring) return -1;
        put16(&rbuf[0], (w->temp_c + 45.0f) * 65535.0f / 175.0f);
        put16(&rbuf[3], (w->rh_pct + 6.0f) * 65535.0f / 125.0f);
        if (w->sht_bad_crc) rbuf[2] ^= 0x5Au;
        w->sht_measuring = false;
        return 0;
    }
    return -1;
}

static int amux_sample(void *ctx, bool pulse, float *mv)
{
    sim_world_t *w = ctx;
    uint8_t amux = (uint8_t)((w->reg[TPS_GPIO_AMUX] & TPS_AMUX_MASK) >> TPS_AMUX_SHIFT);
    bool amp_on = (w->reg[TPS_ENABLE1] & (TPS_EN1_PAMP_EN | TPS_EN1_PGAIN_EN)) ==
                  (TPS_EN1_PAMP_EN | TPS_EN1_PGAIN_EN);
    float v = 0.0f;

    if (w->tps_absent) { *mv = 0.0f; return 0; } /* floating line reads ~0 */

    if (amux == TPS_AMUX_AOUT_PH && amp_on) {
        v = DARK_MV + noise(w);
        if (pulse && (w->reg[TPS_ENABLE2] & TPS_EN2_LEDPIN_EN) &&
            (w->reg[TPS_ENABLE1] & TPS_EN1_LEDLDO_EN)) {
            if (w->reg[TPS_ENABLE2] & TPS_EN2_LEDSEL_B) {
                w->led_pulses_b++;
                v += BASE_BLUE + w->chamber_dirt + K_SMALL_BLUE * w->smoke_small +
                     K_LARGE_BLUE * w->large;
            } else {
                w->led_pulses_a++;
                v += BASE_IR + w->chamber_dirt + K_SMALL_IR * w->smoke_small +
                     K_LARGE_IR * w->large;
            }
        }
    } else if (amux == TPS_AMUX_COO && (w->reg[TPS_CO] & TPS_CO_COAMP_EN)) {
        v = w->co_ppm * 1.0f + noise(w) * 0.5f; /* 1 mV/ppm, matches app default */
    }
    if (v > 3300.0f) v = 3300.0f; /* ADC rail */
    if (v < 0.0f) v = 0.0f;
    *mv = v;
    return 0;
}

static void set_hben(void *ctx, bool on) { ((sim_world_t *)ctx)->hben = on; }
static void set_led(void *ctx, bool on) { ((sim_world_t *)ctx)->led = on; }
static void sim_log(void *ctx, const char *line)
{
    (void)ctx;
    if (sim_log_enabled) printf("  [fw] %s\n", line);
}

const board_io_t *sim_board_io(sim_world_t *w)
{
    static i2c_bus_t bus;
    static board_io_t io;
    bus.write = i2c_write;
    bus.write_read = i2c_write_read;
    bus.ctx = w;
    io.i2c = &bus;
    io.amux_sample_mv = amux_sample;
    io.set_hben = set_hben;
    io.set_status_led = set_led;
    io.log = sim_log;
    io.ctx = w;
    return &io;
}
