#include "tps8802.h"

#include <stddef.h>

void tps8802_default_cfg(tps8802_cfg_t *cfg)
{
    cfg->pgain = 1;       /* 11x */
    cfg->pdac_a = 0x40;   /* ~75 mV: low start, raise on bench */
    cfg->pdac_b = 0x40;
    cfg->tempco_a = 0;
    cfg->tempco_b = 0;
    cfg->co_gain = 1;     /* 300 kOhm */
    cfg->three_terminal_horn = true;
}

int tps8802_read(tps8802_t *dev, uint8_t reg, uint8_t *val)
{
    return dev->bus->write_read(dev->bus->ctx, dev->addr, &reg, 1, val, 1);
}

int tps8802_write(tps8802_t *dev, uint8_t reg, uint8_t val)
{
    uint8_t b[2] = { reg, val };
    int rc = dev->bus->write(dev->bus->ctx, dev->addr, b, 2);
    if (rc == 0 && reg == TPS_ENABLE2) {
        dev->enable2_shadow = val;
    }
    return rc;
}

int tps8802_update(tps8802_t *dev, uint8_t reg, uint8_t mask, uint8_t val)
{
    uint8_t cur;
    int rc = tps8802_read(dev, reg, &cur);
    if (rc != 0) {
        return rc;
    }
    return tps8802_write(dev, reg, (uint8_t)((cur & (uint8_t)~mask) | (val & mask)));
}

int tps8802_init(tps8802_t *dev, const i2c_bus_t *bus, uint8_t addr,
                 const tps8802_cfg_t *cfg)
{
    int rc;
    uint8_t v;

    dev->bus = bus;
    dev->addr = addr;
    dev->enable2_shadow = 0;

    /* Presence check: REVID must be readable. */
    if ((rc = tps8802_read(dev, TPS_REVID, &v)) != 0) return rc;
    /* Clear stale status. */
    if ((rc = tps8802_read(dev, TPS_STATUS1, &v)) != 0) return rc;

    /* Keep VMCU at 3.3 V (host logic level); do not touch other CONFIG1 bits. */
    if ((rc = tps8802_update(dev, TPS_CONFIG1, TPS_CFG1_VMCUSET_MASK,
                             (uint8_t)(TPS_VMCU_3V3 << TPS_CFG1_VMCUSET_SHIFT))) != 0) return rc;
    if ((rc = tps8802_update(dev, TPS_CONFIG2, TPS_CFG2_HORN_SEL_3T,
                             cfg->three_terminal_horn ? TPS_CFG2_HORN_SEL_3T : 0)) != 0) return rc;
    /* Over-temperature enters FAULT. */
    if ((rc = tps8802_update(dev, TPS_CONTROL, TPS_CTL_OTS_EN, TPS_CTL_OTS_EN)) != 0) return rc;

    /* Datasheet: program PDAC and TEMPCO before enabling the LED driver. */
    if ((rc = tps8802_write(dev, TPS_PH_CTRL,
                            (uint8_t)(((cfg->tempco_b & 3u) << 5) |
                                      ((cfg->tempco_a & 3u) << 3) |
                                      (cfg->pgain & 3u)))) != 0) return rc;
    if ((rc = tps8802_write(dev, TPS_LED_DAC_A, cfg->pdac_a)) != 0) return rc;
    if ((rc = tps8802_write(dev, TPS_LED_DAC_B, cfg->pdac_b)) != 0) return rc;

    /* CO amplifier on with chosen gain. */
    if ((rc = tps8802_write(dev, TPS_CO,
                            (uint8_t)(((cfg->co_gain & 3u) << TPS_CO_GAIN_SHIFT) |
                                      TPS_CO_COAMP_EN))) != 0) return rc;

    /* Boost, photo amp, gain stage, LED LDO and interrupt on. */
    if ((rc = tps8802_update(dev, TPS_ENABLE1,
                             TPS_EN1_INT_EN | TPS_EN1_BST_EN | TPS_EN1_PAMP_EN |
                             TPS_EN1_PGAIN_EN | TPS_EN1_LEDLDO_EN,
                             TPS_EN1_INT_EN | TPS_EN1_BST_EN | TPS_EN1_PAMP_EN |
                             TPS_EN1_PGAIN_EN | TPS_EN1_LEDLDO_EN)) != 0) return rc;

    /* LEDEN pin drives LED A; horn blocked until requested. */
    if ((rc = tps8802_write(dev, TPS_ENABLE2, TPS_EN2_LEDPIN_EN)) != 0) return rc;

    /* Unmask the fault flags we act on (mask bit 0 = interrupt enabled),
     * route them to INT_MCU via STATUS_INT. */
    if ((rc = tps8802_write(dev, TPS_MASK,
                            (uint8_t)((uint8_t)~TPS_ST1_FAULT_MASK & 0xFEu) | 0x01u)) != 0) return rc;

    return tps8802_set_amux(dev, TPS_AMUX_AOUT_PH);
}

int tps8802_select_led(tps8802_t *dev, tps_led_t led)
{
    uint8_t v = dev->enable2_shadow | TPS_EN2_LEDPIN_EN;
    v = (led == TPS_LED_B) ? (uint8_t)(v | TPS_EN2_LEDSEL_B)
                           : (uint8_t)(v & (uint8_t)~TPS_EN2_LEDSEL_B);
    return tps8802_write(dev, TPS_ENABLE2, v);
}

int tps8802_set_amux(tps8802_t *dev, tps_amux_t sel)
{
    return tps8802_update(dev, TPS_GPIO_AMUX, TPS_AMUX_MASK,
                          (uint8_t)(((unsigned)sel << TPS_AMUX_SHIFT) & TPS_AMUX_MASK));
}

int tps8802_horn_enable(tps8802_t *dev, bool en)
{
    uint8_t v = en ? (uint8_t)(dev->enable2_shadow | TPS_EN2_HORN_EN)
                   : (uint8_t)(dev->enable2_shadow & (uint8_t)~TPS_EN2_HORN_EN);
    if (v == dev->enable2_shadow) {
        return 0;
    }
    return tps8802_write(dev, TPS_ENABLE2, v);
}

int tps8802_poll_status(tps8802_t *dev, uint8_t *fault_flags)
{
    uint8_t s;
    int rc = tps8802_read(dev, TPS_STATUS1, &s);
    if (rc == 0 && fault_flags != NULL) {
        *fault_flags = (uint8_t)(s & TPS_ST1_FAULT_MASK);
    }
    return rc;
}
