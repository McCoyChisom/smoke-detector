/* Sensirion SHT40 temperature/humidity (I2C 0x44). */
#ifndef SHT40_H
#define SHT40_H
#include <stdint.h>
#include "tps8802.h" /* i2c_bus_t */

#define SHT40_ADDR 0x44u
#define SHT40_CMD_MEASURE_HIGH 0xFDu /* high repeatability, ~8.3 ms max */

uint8_t sht40_crc8(const uint8_t *data, uint32_t len);
/* Start a measurement; read the result >= 10 ms later. */
int sht40_start(const i2c_bus_t *bus);
/* Returns 0 on success, -2 on CRC error. */
int sht40_read(const i2c_bus_t *bus, float *temp_c, float *rh_pct);
#endif
