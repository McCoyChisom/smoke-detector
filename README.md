# Intelligent smoke detector (bench prototype)

> **Not a life-safety device.** This is a bench and learning prototype. It is not designed, tested or certified to EN 14604, UL 217 or EN 50291, and must not replace a certified smoke or CO alarm.

An optical smoke detector with dual-wavelength (IR and blue) scattering, a CO input, and temperature and humidity compensation. It is built around the TI TPS8802 smoke-detector front end, with a TI EK-TM4C1294XL LaunchPad as the host.

## What's here

| Path | Contents |
|---|---|
| [`smoke-detector-electronics-design.md`](smoke-detector-electronics-design.md) | Electronics design: sensor board, host options (TM4C129x, Raspberry Pi 4, ESP32), wiring, power, parts |
| [`firmware/`](firmware/README.md) | Portable C core (detection logic, TPS8802 and SHT40 drivers), simulated sensors and fire/nuisance scenarios, tests, TM4C1294 port |
| `ccs-workspace/smoke_tm4c/` | Code Composer Studio 12.4 project for the LaunchPad, plus build logs and UART captures from the board |

## Status (December 2026)

- **Simulation:** 82/82 checks pass, also with AddressSanitizer and UBSan.
- **Hardware:** builds in CCS 12.4 with 0 errors and 0 warnings, and is flashed and running on an EK-TM4C1294XL with nothing attached. The UART log shows the expected FAULT state.
- **Not done yet:** no sensor hardware (TPS8802EVM, SHT40, CO cell, horn) has been connected. The button and LED haven't been tested by hand. Alarm thresholds are placeholders.

See [`firmware/README.md`](firmware/README.md) for how to build, test and flash it, and for the full hardware test record.
