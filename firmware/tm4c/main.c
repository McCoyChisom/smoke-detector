/*
 * EK-TM4C1294XL board layer for the smoke detector (TivaWare driverlib).
 *
 * NOT YET RUN ON HARDWARE. Build in Code Composer Studio with TivaWare;
 * see README.md. Pin map (3.3 V only):
 *   PB2/PB3  I2C0 SCL/SDA  -> TPS8802 (0x2A), SHT40 (0x44)
 *   PE3      AIN0          <- TPS8802 AMUX_BUF
 *   PM0      out           -> TPS8802 LEDEN
 *   PM1      out           -> TPS8802 HBEN (100k pull-down on the wire)
 *   PM2      in            <- TPS8802 INT_MCU
 *   PJ0      in (USR_SW1)     TEST/HUSH button, on-board
 *   PN1      out (LED D1)     status LED, on-board
 *   PA0/PA1  UART0         -> ICDI virtual COM port, 115200 8N1 log
 */
#include <stdbool.h>
#include <stdint.h>

#include "inc/hw_memmap.h"
#include "driverlib/adc.h"
#include "driverlib/gpio.h"
#include "driverlib/i2c.h"
#include "driverlib/interrupt.h"
#include "driverlib/pin_map.h"
#include "driverlib/sysctl.h"
#include "driverlib/systick.h"
#include "driverlib/timer.h"
#include "driverlib/uart.h"
#include "driverlib/watchdog.h"
#include "utils/uartstdio.h"

#include "app.h"
#include "detector.h"

#define LED_SETTLE_US   100u   /* LEDEN high to ADC trigger; datasheet: pulse < 1 ms */
#define ADC_VREF_MV     3300.0f
#define I2C_TIMEOUT     100000u
#define BUTTON_DEBOUNCE 3u     /* x 10 ms */

static uint32_t g_sysclk;
static volatile uint32_t g_ms;

void SysTick_Handler(void) { g_ms++; }

/* ------------------------------------------------------------ I2C0 */
static int i2c_wait(void)
{
    uint32_t n = 0;
    /* TM4C129: busy can lag the control write by a few cycles. */
    while (!I2CMasterBusy(I2C0_BASE) && n++ < 1000u) { }
    n = 0;
    while (I2CMasterBusy(I2C0_BASE)) {
        if (n++ > I2C_TIMEOUT) return -3;
    }
    return (I2CMasterErr(I2C0_BASE) != I2C_MASTER_ERR_NONE) ? -1 : 0;
}

static int i2c_write(void *ctx, uint8_t addr, const uint8_t *buf, uint16_t len)
{
    uint16_t i;
    (void)ctx;
    if (len == 0u) return -1;
    I2CMasterSlaveAddrSet(I2C0_BASE, addr, false);
    I2CMasterDataPut(I2C0_BASE, buf[0]);
    if (len == 1u) {
        I2CMasterControl(I2C0_BASE, I2C_MASTER_CMD_SINGLE_SEND);
        return i2c_wait();
    }
    I2CMasterControl(I2C0_BASE, I2C_MASTER_CMD_BURST_SEND_START);
    if (i2c_wait() != 0) {
        I2CMasterControl(I2C0_BASE, I2C_MASTER_CMD_BURST_SEND_ERROR_STOP);
        return -1;
    }
    for (i = 1; i < len; i++) {
        I2CMasterDataPut(I2C0_BASE, buf[i]);
        I2CMasterControl(I2C0_BASE, (i + 1u == len) ? I2C_MASTER_CMD_BURST_SEND_FINISH
                                                    : I2C_MASTER_CMD_BURST_SEND_CONT);
        if (i2c_wait() != 0) {
            I2CMasterControl(I2C0_BASE, I2C_MASTER_CMD_BURST_SEND_ERROR_STOP);
            return -1;
        }
    }
    return 0;
}

static int i2c_write_read(void *ctx, uint8_t addr, const uint8_t *wbuf, uint16_t wlen,
                          uint8_t *rbuf, uint16_t rlen)
{
    uint16_t i;
    (void)ctx;
    if (wlen > 1u || rlen == 0u) return -1; /* only register-pointer writes needed */
    if (wlen == 1u) {
        I2CMasterSlaveAddrSet(I2C0_BASE, addr, false);
        I2CMasterDataPut(I2C0_BASE, wbuf[0]);
        I2CMasterControl(I2C0_BASE, I2C_MASTER_CMD_BURST_SEND_START);
        if (i2c_wait() != 0) {
            I2CMasterControl(I2C0_BASE, I2C_MASTER_CMD_BURST_SEND_ERROR_STOP);
            return -1;
        }
    }
    I2CMasterSlaveAddrSet(I2C0_BASE, addr, true); /* repeated start */
    if (rlen == 1u) {
        I2CMasterControl(I2C0_BASE, I2C_MASTER_CMD_SINGLE_RECEIVE);
        if (i2c_wait() != 0) return -1;
        rbuf[0] = (uint8_t)I2CMasterDataGet(I2C0_BASE);
        return 0;
    }
    for (i = 0; i < rlen; i++) {
        uint32_t cmd = (i == 0u) ? I2C_MASTER_CMD_BURST_RECEIVE_START
                     : (i + 1u == rlen) ? I2C_MASTER_CMD_BURST_RECEIVE_FINISH
                     : I2C_MASTER_CMD_BURST_RECEIVE_CONT;
        I2CMasterControl(I2C0_BASE, cmd);
        if (i2c_wait() != 0) {
            I2CMasterControl(I2C0_BASE, I2C_MASTER_CMD_BURST_RECEIVE_ERROR_STOP);
            return -1;
        }
        rbuf[i] = (uint8_t)I2CMasterDataGet(I2C0_BASE);
    }
    return 0;
}

/* ------------------------------------------- AMUX_BUF sampling (ADC0) */
/* Timer0A (one-shot) triggers ADC0 sequencer 3 a fixed LED_SETTLE_US
 * after LEDEN rises, so the photo sample lands at the same point in
 * every pulse. Interrupts are masked for the ~120 us pulse. */
static int amux_sample_mv(void *ctx, bool pulse_led, float *mv)
{
    uint32_t raw[1];
    uint32_t n = 0;
    bool was_disabled;
    (void)ctx;

    ADCIntClear(ADC0_BASE, 3);
    TimerLoadSet(TIMER0_BASE, TIMER_A, (g_sysclk / 1000000u) * LED_SETTLE_US);

    was_disabled = IntMasterDisable();
    if (pulse_led) GPIOPinWrite(GPIO_PORTM_BASE, GPIO_PIN_0, GPIO_PIN_0);
    TimerEnable(TIMER0_BASE, TIMER_A);
    while (!ADCIntStatus(ADC0_BASE, 3, false)) {
        if (n++ > 100000u) break;
    }
    GPIOPinWrite(GPIO_PORTM_BASE, GPIO_PIN_0, 0);
    if (!was_disabled) IntMasterEnable();

    if (!ADCIntStatus(ADC0_BASE, 3, false)) return -1;
    ADCSequenceDataGet(ADC0_BASE, 3, raw);
    ADCIntClear(ADC0_BASE, 3);
    *mv = (float)raw[0] * ADC_VREF_MV / 4095.0f;
    return 0;
}

/* ------------------------------------------------------------ outputs */
static void set_hben(void *ctx, bool on)
{
    (void)ctx;
    GPIOPinWrite(GPIO_PORTM_BASE, GPIO_PIN_1, on ? GPIO_PIN_1 : 0);
}

static void set_status_led(void *ctx, bool on)
{
    (void)ctx;
    GPIOPinWrite(GPIO_PORTN_BASE, GPIO_PIN_1, on ? GPIO_PIN_1 : 0);
}

static void log_line(void *ctx, const char *line)
{
    (void)ctx;
    UARTprintf("%s\r\n", line);
}

/* --------------------------------------------------------------- init */
static void board_init(void)
{
    /* 120 MHz from the 25 MHz crystal. TivaWare 2.2.x examples use
     * SYSCTL_CFG_VCO_240; 2.1.x used SYSCTL_CFG_VCO_480. */
    g_sysclk = SysCtlClockFreqSet(SYSCTL_XTAL_25MHZ | SYSCTL_OSC_MAIN |
                                  SYSCTL_USE_PLL | SYSCTL_CFG_VCO_240, 120000000u);

    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOA);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOB);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOE);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOJ);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOM);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPION);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_UART0);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_I2C0);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_ADC0);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_TIMER0);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_WDOG0);
    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_WDOG0)) { }
    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOM)) { }

    /* Outputs low first: horn and LED off before anything else. */
    GPIOPinTypeGPIOOutput(GPIO_PORTM_BASE, GPIO_PIN_0 | GPIO_PIN_1);
    GPIOPinWrite(GPIO_PORTM_BASE, GPIO_PIN_0 | GPIO_PIN_1, 0);
    GPIOPinTypeGPIOInput(GPIO_PORTM_BASE, GPIO_PIN_2);
    GPIOPinTypeGPIOOutput(GPIO_PORTN_BASE, GPIO_PIN_1);
    GPIOPinTypeGPIOInput(GPIO_PORTJ_BASE, GPIO_PIN_0);
    GPIOPadConfigSet(GPIO_PORTJ_BASE, GPIO_PIN_0, GPIO_STRENGTH_2MA, GPIO_PIN_TYPE_STD_WPU);

    /* UART0 log */
    GPIOPinConfigure(GPIO_PA0_U0RX);
    GPIOPinConfigure(GPIO_PA1_U0TX);
    GPIOPinTypeUART(GPIO_PORTA_BASE, GPIO_PIN_0 | GPIO_PIN_1);
    UARTStdioConfig(0, 115200, g_sysclk);

    /* I2C0, 100 kHz */
    GPIOPinConfigure(GPIO_PB2_I2C0SCL);
    GPIOPinConfigure(GPIO_PB3_I2C0SDA);
    GPIOPinTypeI2CSCL(GPIO_PORTB_BASE, GPIO_PIN_2);
    GPIOPinTypeI2C(GPIO_PORTB_BASE, GPIO_PIN_3);
    I2CMasterInitExpClk(I2C0_BASE, g_sysclk, false);

    /* ADC0 seq 3, AIN0 (PE3), timer trigger, 16x hardware averaging */
    GPIOPinTypeADC(GPIO_PORTE_BASE, GPIO_PIN_3);
    ADCClockConfigSet(ADC0_BASE, ADC_CLOCK_SRC_PIOSC | ADC_CLOCK_RATE_FULL, 1);
    ADCHardwareOversampleConfigure(ADC0_BASE, 16);
    ADCSequenceDisable(ADC0_BASE, 3);
    ADCSequenceConfigure(ADC0_BASE, 3, ADC_TRIGGER_TIMER, 0);
    ADCSequenceStepConfigure(ADC0_BASE, 3, 0, ADC_CTL_CH0 | ADC_CTL_IE | ADC_CTL_END);
    ADCSequenceEnable(ADC0_BASE, 3);
    ADCIntClear(ADC0_BASE, 3);

    /* Timer0A one-shot -> ADC trigger */
    TimerConfigure(TIMER0_BASE, TIMER_CFG_ONE_SHOT);
    TimerControlTrigger(TIMER0_BASE, TIMER_A, true);
    TimerADCEventSet(TIMER0_BASE, TIMER_ADC_TIMEOUT_A);

    /* 1 ms tick */
    SysTickPeriodSet(g_sysclk / 1000u);
    SysTickIntRegister(SysTick_Handler);
    SysTickIntEnable();
    SysTickEnable();
    IntMasterEnable();

    /* Watchdog: first timeout (1 s) raises an interrupt that is never
     * cleared if the main loop hangs; the second timeout resets. */
    WatchdogReloadSet(WATCHDOG0_BASE, g_sysclk);
    WatchdogResetEnable(WATCHDOG0_BASE);
    WatchdogStallEnable(WATCHDOG0_BASE); /* pause while halted in the debugger */
    WatchdogEnable(WATCHDOG0_BASE);
}

/* --------------------------------------------------------------- main */
int main(void)
{
    static i2c_bus_t bus;
    static board_io_t io;
    static app_t app;
    app_config_t acfg;
    det_config_t dcfg;
    uint32_t last = 0, pressed_for = 0;
    bool reported = false;

    board_init();
    UARTprintf("\r\nsmoke detector bench prototype (not a certified alarm)\r\n");
    if (SysCtlResetCauseGet() & SYSCTL_CAUSE_WDOG0) {
        UARTprintf("reset cause: watchdog\r\n");
    }
    SysCtlResetCauseClear(SysCtlResetCauseGet());

    bus.write = i2c_write;
    bus.write_read = i2c_write_read;
    bus.ctx = 0;
    io.i2c = &bus;
    io.amux_sample_mv = amux_sample_mv;
    io.set_hben = set_hben;
    io.set_status_led = set_status_led;
    io.log = log_line;
    io.ctx = 0;

    app_default_config(&acfg);
    det_default_config(&dcfg);
    (void)app_init(&app, &acfg, &dcfg, &io, g_ms);

    for (;;) {
        uint32_t now = g_ms;
        if (now - last < 10u) continue;
        last = now;

        /* USR_SW1 is active low; act once per press. */
        if (GPIOPinRead(GPIO_PORTJ_BASE, GPIO_PIN_0) == 0) {
            if (++pressed_for >= BUTTON_DEBOUNCE && !reported) {
                app_button(&app, now);
                reported = true;
            }
        } else {
            pressed_for = 0;
            reported = false;
        }

        app_poll(&app, now);
        WatchdogIntClear(WATCHDOG0_BASE);
    }
}
