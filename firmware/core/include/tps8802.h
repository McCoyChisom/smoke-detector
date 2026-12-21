/*
 * TPS8802 smoke/CO alarm AFE driver (portable, I2C via callbacks).
 *
 * Register map from TI datasheet SLVSF25C, section 8.6 (read 2026-12-07).
 * Only fields used by this firmware are defined. ENABLE1 bit 7 was not
 * visible in the copy read; it is never written here.
 */
#ifndef TPS8802_H
#define TPS8802_H

#include <stdbool.h>
#include <stdint.h>

#define TPS8802_ADDR_CSEL_VMCU 0x2Au /* EVM J6 to VMCU (GUI default) */
#define TPS8802_ADDR_CSEL_GND  0x3Fu

/* Register offsets */
#define TPS_REVID      0x00u
#define TPS_STATUS1    0x01u /* read-to-clear */
#define TPS_STATUS2    0x02u
#define TPS_MASK       0x03u
#define TPS_CONFIG1    0x04u
#define TPS_CONFIG2    0x05u
#define TPS_ENABLE1    0x06u
#define TPS_ENABLE2    0x07u
#define TPS_CONTROL    0x08u
#define TPS_SLPTMR1    0x09u
#define TPS_SLPTMR2    0x0Au
#define TPS_GPIO_AMUX  0x0Bu
#define TPS_CO_BATTEST 0x0Cu
#define TPS_CO         0x0Du
#define TPS_VBOOST     0x0Eu
#define TPS_LEDLDO     0x0Fu
#define TPS_PH_CTRL    0x10u
#define TPS_LED_DAC_A  0x11u
#define TPS_LED_DAC_B  0x12u

/* STATUS1 */
#define TPS_ST1_SLP_DONE   (1u << 7)
#define TPS_ST1_VCCLOW     (1u << 6)
#define TPS_ST1_MCULDO_ERR (1u << 5)
#define TPS_ST1_OTS_ERR    (1u << 4)
#define TPS_ST1_OTS_WRN    (1u << 3)
#define TPS_ST1_BST_nACT   (1u << 2)
#define TPS_ST1_BST_ERR    (1u << 1)
#define TPS_ST1_INT_UNIT   (1u << 0)
/* Flags this firmware treats as a hardware fault */
#define TPS_ST1_FAULT_MASK (TPS_ST1_VCCLOW | TPS_ST1_MCULDO_ERR | \
                            TPS_ST1_OTS_ERR | TPS_ST1_BST_ERR)

/* STATUS2 */
#define TPS_ST2_MCU_PG (1u << 1)
#define TPS_ST2_BST_PG (1u << 0)

/* CONFIG1: VMCUSET bits 4..3 (0=1.5 1=1.8 2=2.5 3=3.3 V) */
#define TPS_CFG1_VMCUSET_SHIFT 3u
#define TPS_CFG1_VMCUSET_MASK  (3u << 3)
#define TPS_VMCU_3V3           3u

/* CONFIG2 */
#define TPS_CFG2_HORN_SEL_3T (1u << 4) /* 1 = three-terminal piezo */

/* ENABLE1 */
#define TPS_EN1_BATTEST_EN (1u << 6)
#define TPS_EN1_INT_EN     (1u << 5)
#define TPS_EN1_BST_EN     (1u << 4)
#define TPS_EN1_PAMP_EN    (1u << 3)
#define TPS_EN1_PGAIN_EN   (1u << 2)
#define TPS_EN1_LEDLDO_EN  (1u << 0)

/* ENABLE2 */
#define TPS_EN2_LEDSEL_B   (1u << 7) /* LEDEN pin drives LED B when set */
#define TPS_EN2_BST_CHARGE (1u << 6)
#define TPS_EN2_INT_DIR    (1u << 3)
#define TPS_EN2_LEDPIN_EN  (1u << 2)
#define TPS_EN2_HORN_EN    (1u << 1) /* HBEN pin enables horn when set */
#define TPS_EN2_SLP_EN     (1u << 0)

/* CONTROL */
#define TPS_CTL_MCU_DIS   (1u << 5)
#define TPS_CTL_OTS_EN    (1u << 2)
#define TPS_CTL_SOFTRESET (1u << 1)

/* GPIO_AMUX: AMUX_SEL bits 5..4 */
#define TPS_AMUX_SHIFT 4u
#define TPS_AMUX_MASK  (3u << 4)
typedef enum {
    TPS_AMUX_OFF = 0,
    TPS_AMUX_COO = 1,     /* CO amplifier output */
    TPS_AMUX_AOUT_PH = 2, /* photo gain amplifier output */
    TPS_AMUX_PDO = 3      /* photodiode amplifier output */
} tps_amux_t;

/* CO register */
#define TPS_CO_COAMP_EN (1u << 0)
#define TPS_CO_GAIN_SHIFT 3u /* 0=1100k 1=300k 2=500k 3=800k */

/* PH_CTRL: PGAIN bits 1..0 (0=5x 1=11x 2=20x 3=35x), TEMPCOA 4..3, TEMPCOB 6..5 */
#define TPS_PH_PREF_SEL (1u << 2)

typedef enum { TPS_LED_A = 0, TPS_LED_B = 1 } tps_led_t;

/* I2C callbacks: return 0 on success. */
typedef struct {
    int (*write)(void *ctx, uint8_t addr7, const uint8_t *buf, uint16_t len);
    int (*write_read)(void *ctx, uint8_t addr7, const uint8_t *wbuf, uint16_t wlen,
                      uint8_t *rbuf, uint16_t rlen);
    void *ctx;
} i2c_bus_t;

typedef struct {
    const i2c_bus_t *bus;
    uint8_t addr;
    uint8_t enable2_shadow;
} tps8802_t;

/* Bench settings applied by tps8802_init. Values are starting points
 * for the EVM, to be tuned on the bench, not certified settings. */
typedef struct {
    uint8_t pgain;      /* 0..3 */
    uint8_t pdac_a;     /* LED A drive DAC, 0..255 => 0..300 mV */
    uint8_t pdac_b;     /* LED B drive DAC */
    uint8_t tempco_a;   /* 0..3 */
    uint8_t tempco_b;   /* 0..3 */
    uint8_t co_gain;    /* 0..3 */
    bool three_terminal_horn;
} tps8802_cfg_t;

void tps8802_default_cfg(tps8802_cfg_t *cfg);
int tps8802_read(tps8802_t *dev, uint8_t reg, uint8_t *val);
int tps8802_write(tps8802_t *dev, uint8_t reg, uint8_t val);
int tps8802_update(tps8802_t *dev, uint8_t reg, uint8_t mask, uint8_t val);
int tps8802_init(tps8802_t *dev, const i2c_bus_t *bus, uint8_t addr,
                 const tps8802_cfg_t *cfg);
/* Route the LEDEN pin to LED A or LED B. */
int tps8802_select_led(tps8802_t *dev, tps_led_t led);
int tps8802_set_amux(tps8802_t *dev, tps_amux_t sel);
/* Allow (or block) the HBEN pin from starting the horn. */
int tps8802_horn_enable(tps8802_t *dev, bool en);
/* Reads STATUS1 (clears it). Returns 0 and sets *fault_flags to the
 * fault bits that were set. */
int tps8802_poll_status(tps8802_t *dev, uint8_t *fault_flags);

#endif
