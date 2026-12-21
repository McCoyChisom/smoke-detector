#include "sht40.h"

uint8_t sht40_crc8(const uint8_t *data, uint32_t len)
{
    uint8_t crc = 0xFFu;
    uint32_t i;
    int b;
    for (i = 0; i < len; i++) {
        crc = (uint8_t)(crc ^ data[i]);
        for (b = 0; b < 8; b++) {
            crc = (uint8_t)((crc & 0x80u) ? (((unsigned)crc << 1) ^ 0x31u) : ((unsigned)crc << 1));
        }
    }
    return crc;
}

int sht40_start(const i2c_bus_t *bus)
{
    uint8_t cmd = SHT40_CMD_MEASURE_HIGH;
    return bus->write(bus->ctx, SHT40_ADDR, &cmd, 1);
}

int sht40_read(const i2c_bus_t *bus, float *temp_c, float *rh_pct)
{
    uint8_t r[6];
    int rc = bus->write_read(bus->ctx, SHT40_ADDR, 0, 0, r, 6);
    float rh;
    if (rc != 0) return rc;
    if (sht40_crc8(&r[0], 2) != r[2] || sht40_crc8(&r[3], 2) != r[5]) return -2;
    *temp_c = -45.0f + 175.0f * (float)((r[0] << 8) | r[1]) / 65535.0f;
    rh = -6.0f + 125.0f * (float)((r[3] << 8) | r[4]) / 65535.0f;
    if (rh < 0.0f) rh = 0.0f;
    if (rh > 100.0f) rh = 100.0f;
    *rh_pct = rh;
    return 0;
}
