# Intelligent smoke detector firmware (TM4C1294 + TPS8802)

Bench and learning prototype. **Not a certified smoke or CO alarm** (EN 14604, UL 217, EN 50291). Do not use it in place of a real alarm.

Status on 2026-12-08: the firmware core passes its tests in simulation. The firmware **builds in CCS 12.4 and runs on a real EK-TM4C1294XL** (boot, clock, UART log, I2C timeout handling, main loop). No sensor hardware (TPS8802EVM, SHT40, CO cell, horn) has been connected yet.

## What it does

Every second the firmware:

1. Reads the TPS8802 photo amplifier three times: dark, IR LED pulse (LED A) and blue LED pulse (LED B). The TM4C timer triggers the ADC 100 µs after LEDEN rises, so every sample lands at the same point in the pulse.
2. Reads the CO amplifier output (COO) and the SHT40 temperature and humidity.
3. Runs the detector:
   - **Smoke**: IR rise above a slowly tracked clean-air baseline.
   - **Dual-ray check**: smoke has small particles that scatter blue light about twice as much as IR. Steam and dust have large particles with a blue/IR ratio near 1. A low ratio holds the alarm back.
   - **Steam check**: humidity rising more than 10 %/min also holds the alarm back.
   - **Hard limit**: very dense smoke alarms anyway, whatever the ratio or humidity says.
   - **Corroboration**: CO at 30 ppm or more, or temperature rising 3 °C/min or more, lowers the smoke threshold and overrides the steam check.
   - **Heat**: alarm at 57 °C or when temperature rises 8 °C/min.
   - **CO**: alarm at 50 ppm for 60 min, 100 ppm for 10 min, or 300 ppm for 1 min.
   - **Supervision**: no data, dark level out of range, chamber dirty (baseline drift), TPS8802 fault flags, SHT40 or CO missing.
4. Sounds the horn: temporal-3 pattern for smoke and heat, temporal-4 for CO, a short chirp every 40 s for faults.
5. Handles the button (USR_SW1): self-test when quiet, 10-minute hush for light smoke. Hush is refused for dense smoke, heat or CO.

**All thresholds are starting points, not calibrated values.** They live in `det_default_config()` and must be tuned with the real chamber.

## Layout

| Path | What |
|---|---|
| `core/` | Portable C99: detector, TPS8802 driver, SHT40 driver, app loop. No hardware access |
| `tm4c/main.c` | EK-TM4C1294XL board layer (TivaWare driverlib) |
| `sim/` | Simulated TPS8802 (register file on a fake I2C bus), simulated SHT40, room and fire scenarios, `smoke_sim_cli` |
| `tests/test_all.c` | Driver, detector and end-to-end scenario tests |
| `sim-results/` | CSV output of the scenarios, one row per second |

The simulator runs the **same** `app.c` and driver code as the board. Only the I2C and ADC functions are swapped, so the tests also check that the driver selects the right LED and AMUX channel before each sample.

## Build and run the tests (Ubuntu laptop)

Run these on your Ubuntu laptop, one at a time:

```
sudo apt install build-essential cmake
```
```
cmake -S . -B build
```
```
cmake --build build
```
```
./build/test_all
```

Run one scenario and get CSV output (add `--log` to see the firmware's own log lines):

```
./build/smoke_sim_cli steam
```

Run `./build/smoke_sim_cli` with no arguments to list the scenarios.

## Results so far (simulation only, run 2026-12-07 in the cloud build environment)

`./build/test_all`: **82 checks, 0 failed** (v0.1.1). The same pass with AddressSanitizer and UBSan. The core also cross-compiles cleanly for Cortex-M4F with `arm-none-eabi-gcc 13.2` and `-Wall -Wextra -Wconversion -Wdouble-promotion -Werror` (about 5 KB of code).

| Scenario | Expected | Result |
|---|---|---|
| Clean air, 1 hour | No alarm, no faults | No alarm |
| Smouldering fire (slow smoke + CO) | Alarm | Alarm at 302 s |
| Flaming fire (fast smoke + heat) | Alarm | Alarm at 12 s |
| Heat only, 12 °C/min | Alarm | Alarm at 42 s |
| Shower steam | No alarm | No alarm (pre-alarm only) |
| Dust puff | No alarm | No alarm (pre-alarm only) |
| Steam dense enough to hit the hard limit | Alarm (by design) | Alarm at 37 s |
| CO 150 ppm | CO alarm after 10 min, not before; not hushable | CO alarm at 599 s; hush refused |
| Light smoke + hush | Silent 10 min, then alarm again | Pass |
| Dense smoke + hush | Hush refused | Pass |
| Button in normal state | 5 s self-test, temporal-3 | Pass |
| TPS8802 unplugged, then back | FAULT, then recover | Pass |
| SHT40 missing or bad CRC | ENV fault reported, smoke still detected | Pass |
| No samples for 5 s | FAULT | Pass |
| Chamber dirt (time-compressed to 6 h) | DIRTY fault, no false alarm | Pass |

These numbers come from the simulator's own physics model. The blue/IR ratios (2:1 for smoke, 1:1 for steam and dust) and the signal sizes are assumptions. Real values must be measured on the bench.

## Hardware test record

| Date | Test | Hardware | Result |
|---|---|---|---|
| 2026-12-07 | CCS 12.4 headless build, TI ARM 20.2.7.LTS | Williams' PC | 0 errors, 0 warnings. 20,710 B flash, 3,792 B RAM |
| 2026-12-08 | Flash with DSLite 12.4 (erase, program, verify, run) | EK-TM4C1294XL alone, USB DEBUG port | Verification successful |
| 2026-12-08 | UART log, COM4 115200 8N1, 40 s, no buttons | EK-TM4C1294XL alone | Banner, "init: TPS8802 not responding", status line every 10 s, faults=0x3a (DARK_RANGE, AFE, ENV, CO, all expected with nothing attached), no watchdog reset |
| 2026-12-08 | Found on hardware: with no TPS8802 at boot the state stayed STARTUP and would have learned a baseline from a dead signal | EK-TM4C1294XL alone | Fixed in v0.1.1: goes to FAULT and learns the baseline only once the AFE answers (new simulation test) |
| 2026-12-08 | v0.1.1 rebuilt in CCS and reflashed; UART log, no buttons | EK-TM4C1294XL alone | 0 errors, 0 warnings. FAULT from the first status line (t=31 ms), never STARTUP, faults=0x3a. Logs: `ccs-workspace/build-v0.1.1.log`, `ccs-workspace/uart-capture-v0.1.1.txt` |
| — | Button, status LED, TPS8802, SHT40, CO, horn | — | Not tested |

## Building for the LaunchPad (Code Composer Studio)

The project already exists at `smoke-detector\ccs-workspace\smoke_tm4c` on Williams' PC. Note: the "ä" in the OneDrive path breaks CCS's gmake. Map the folder first, for example `subst S: "<path to smoke-detector>"`, and build with `-data S:\ccs-workspace`, or use Windows short paths.

Steps used to create it (for a fresh setup):

1. Install TivaWare for C Series from ti.com (TI account needed).
2. In CCS: **New CCS Project**, target **TM4C1294NCPDT**, connection **Stellaris In-Circuit Debug Interface**, empty project.
3. Add the files `core/src/*.c`, `tm4c/main.c` and TivaWare's `utils/uartstdio.c`.
4. Include paths: `core/include` and the TivaWare root folder. Link `driverlib/ccs/Debug/driverlib.lib`.
5. Predefined symbols: `PART_TM4C1294NCPDT` and `TARGET_IS_TM4C129_RA2`.
6. Set the printf support to **full** (the log uses `%f`), and the stack to at least 2048 bytes.
7. If your TivaWare is 2.1.x, change `SYSCTL_CFG_VCO_240` to `SYSCTL_CFG_VCO_480` in `tm4c/main.c`.
8. Open the LaunchPad's virtual COM port at 115200 8N1 to see the log.

The debug connection file is `targetConfigs/Tiva TM4C1294NCPDT.ccxml` (Stellaris ICDI). Flash from the command line with `DSLite.exe flash -c <ccxml> -e -f -v -u <smoke_tm4c.out>`.

## Wiring (3.3 V only)

| LaunchPad pin | Goes to | Notes |
|---|---|---|
| PB2 (I2C0 SCL), PB3 (I2C0 SDA) | TPS8802EVM SCL/SDA, SHT40 SCL/SDA | TPS8802 at 0x2A (J6 to VMCU), SHT40 at 0x44 |
| PE3 (AIN0) | TPS8802 AMUX_BUF | 0 to 3.3 V only |
| PM0 | TPS8802 LEDEN | |
| PM1 | TPS8802 HBEN | Add 100 kΩ to GND so the horn stays off while the LaunchPad resets |
| PM2 | TPS8802 INT_MCU | Read only for now |
| GND | EVM AGND | One common ground point |
| USR_SW1 (PJ0), LED D1 (PN1) | on board | Button and status LED |

Before connecting: set EVM switch S1 so VMCU is 3.3 V, and do **not** join the LaunchPad 3.3 V to the EVM VMCU. Check each EVM header pin against the TPS8802EVM user's guide (SLVUBR8) on the physical board before power-on.

## Known limitations

- The horn is driven by the TPS8802. If the TPS8802 dies, the firmware reports FAULT but cannot sound. A real product would need an independent sounder path.
- CO conversion (`co_mv_per_ppm`) is a placeholder. It depends on the CO cell's sensitivity and the COGAIN resistor, and needs a calibration step with the real cell.
- No Ethernet reporting yet. The log goes to UART only.
- Hardware watchdog is set to reset after about 2 s of main-loop hang. Untested.
- No low-power or battery mode.

## Hardware-dependent checks still to do

- [x] Build in CCS and flash the LaunchPad, UART log (2026-12-08)
- [ ] Button (USR_SW1) and LED D1 by hand
- [ ] TPS8802EVM answers on I2C at 0x2A
- [ ] AMUX_BUF readings with LED pulses; tune `LED_SETTLE_US`, PDAC and PGAIN
- [ ] Horn sounds with HBEN and HORN_EN
- [ ] SHT40 readings
- [ ] Real chamber: clean-air baseline, smoke-test aerosol, steam test, blue/IR ratios
- [ ] CO cell calibration
