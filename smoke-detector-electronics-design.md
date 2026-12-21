# Intelligent smoke detector: electronics design (bench prototype)

Version 0.2, 2026-12-07. Status: design plus simulated firmware for the TM4C1294 (see firmware/). No hardware built or tested yet. TM4C1294 chosen as first host.

> **Not a life-safety device.** This is a bench and learning prototype. It is not designed, tested or certified to EN 14604 or UL 217, and must not replace a certified smoke alarm in a home.

## 1. Goal and approach

One sensor-and-alarm board that works with any of three host controllers:

| Host | Board assumed | Role it fits best |
|---|---|---|
| TI TM4C129x | EK-TM4C1294XL LaunchPad (TM4C1294NCPDT) | Reference build. Deterministic sampling, on-chip 12-bit ADC, Ethernet, Code Composer Studio |
| ESP32 | ESP32-DevKitC (ESP32-WROOM-32) | Wireless variant (Wi-Fi/MQTT), cheapest, battery possible later |
| Raspberry Pi 4 | Your existing Pi 4 (8 GB) | Gateway or "smart" variant with logging/ML. Has no ADC, so it needs an external one |

The key idea is that the analog sensing and the horn sit on one shared board (built around TI's **TPS8802** smoke/CO alarm front-end). Each host only sees a 3.3 V header: I2C, one analog line, and four GPIOs. Only the firmware and pin map change between hosts.

## 2. Block diagram

```
                     +--------------------------------------------------------------+
                     |          SENSOR & ALARM BOARD (TPS8802EVM in phase 1)         |
 Photo chamber  ---> |  PDO/photodiode amp --+                                       |
 IR LED  <---------- |  LED driver A         |   AMUX_BUF (analog out) -------------+--> host ADC (or ADS1115 on Pi)
 Blue LED <--------- |  LED driver B         |                                       |
 CO cell (J17) ----> |  CO amp --------------+                                       |
 Piezo horn <------- |  Horn driver (HBEN)   <-------------------------------- HBEN --+-- host GPIO
                     |  Boost (VBST)                                   LEDEN ---------+-- host GPIO (timed pulse)
 Bench PSU 5 V ----> |  VBAT     VMCU LDO = 3.3 V (logic ref only)    GPIO/INT ------+--> host GPIO (input)
                     |  I2C (0x2A) <---------------------------------- SDA/SCL -------+-- host I2C
                     +--------------------------------------------------------------+
                                     |  shared I2C bus (3.3 V)
           +-------------------------+-------------------------+
           |                                                   |
   SHT40 temp/RH (0x44)                             BME688 gas/VOC (0x77, optional)

   Host also drives: status LED, TEST/HUSH button, network (Ethernet / Wi-Fi), logging.
```

## 3. Why the TPS8802

Checked on ti.com on 2026-12-07 ([product page](https://www.ti.com/product/TPS8802), [datasheet SLVSF25C](https://www.ti.com/document-viewer/TPS8802/datasheet)):

- Active part. Supply 2 V to 15.6 V. 38-pin HTSSOP.
- Photo chamber front-end: two programmable LED drivers (so **dual-ray IR + blue** sensing is possible), low-offset photodiode amplifier with programmable gain.
- CO front-end: low-offset amplifier for a 2-terminal electrochemical CO cell.
- Self-resonant piezo horn driver with its own boost converter, battery test load, multi-alarm interconnect.
- Programmable LDO for an MCU, I2C configuration.
- **No ADC inside.** Measurements come out on an analog buffer (AMUX_BUF), so the host must sample it. This is the single biggest difference between the three hosts.

From the EVM user guide ([SLVUBR8](https://edgeworker.ti.com/lit/pdf/slvubr8), [TPS8802EVM](https://www.ti.com/tool/TPS8802EVM)):

- The EVM has an IR LED (D6), a blue LED (D8) and a photodiode (D7) on board. These can be removed and wired to a real smoke chamber; keep photodiode wires short.
- CO cell goes on the J17 screw terminals. Horn goes on J13 (HORNSL / HORNBR), and a 3-terminal piezo's feedback wire on J10 (PIEZOF) with J11/J12 fitted.
- Power on VBAT/PGND, 2 V to 15.5 V, 100 mA, with boost peaks up to 600 mA. Switch S1 sets VMCU to 1.5, 1.8, 2.5 or **3.3 V**.
- I2C address set by J6: **0x2A** (J6 to VMCU, GUI default) or 0x3F (J6 to AGND).
- The smoke chamber and CO sensor are **not included** with the EVM.

Alternative considered: Analog Devices **ADPD188BI** (integrated blue + IR optical module with digital output, "recommended for new designs"). It removes the ADC problem but runs on a lower logic voltage and adds level shifting, and it has no CO or horn path. Keep it as a phase-2 option if the Pi variant becomes the main one.

## 4. Phased hardware plan

1. **Phase 1, no soldering:** TPS8802EVM + host on jumper wires. Use the on-board LEDs and photodiode to prove the signal chain (a hand or white card above the optics gives a reflection change). Horn and CO cell on the screw terminals.
2. **Phase 2:** Move the optics into a real photoelectric chamber (salvaged from a cheap photoelectric alarm, or bought). Add SHT40 and the dual-ray algorithm. Smoke testing with a smoke-test aerosol, outdoors or in a ventilated test box.
3. **Phase 3:** Own PCB: TPS8802 + chamber footprint + header, laid out from the EVM reference.

## 5. Shared host header (3.3 V logic on every line)

| Signal | Direction (from host) | Notes |
|---|---|---|
| 3V3_REF | none | EVM VMCU (S1 = 3.3 V). **Do not tie the host 3.3 V rail to VMCU**; two regulators would fight. Connect only for reference if a level check is needed |
| GND | none | Common ground between host, EVM (AGND/PGND star point) and bench supply |
| SDA, SCL | bidir / out | I2C, 100 kHz to start. Pull-ups to 3.3 V once on the bus (check the EVM and the host board's own pull-ups before adding more) |
| AMUX_BUF | in (analog) | 0 to 3.3 V max. Photo or CO reading, selected over I2C |
| LEDEN | out | Pulse that fires the selected LED. Host samples AMUX_BUF near the end of the pulse |
| HBEN | out | Horn enable. Host drives it low by default (pull-down on the host side) |
| TPS_INT | in | TPS8802 INT_MCU pin (fault and wake interrupt, per datasheet SLVSF25C) |
| TEST_BTN | in | Host-side push button to GND, internal pull-up |
| STATUS_LED | out | Host-side LED + 330 Ω to GND |

I2C address map: TPS8802 0x2A, SHT40 0x44, BME688 0x77 (or 0x76), ADS1115 0x48 (Pi only). No clashes.

## 6. Pin maps per host

> These pin maps cover the shared header above only. They are proposals until you confirm the exact board you own. The EVM-side header pins must be matched to SLVUBR8 on the real board before power-on.

### 6.1 TM4C1294 (EK-TM4C1294XL)

| Signal | MCU pin | Notes |
|---|---|---|
| SCL / SDA | PB2 / PB3 (I2C0) | BoosterPack 1 I2C |
| AMUX_BUF | PE3 (AIN0) | ADC0 sequencer triggered from a timer so the sample lands at a fixed point in the LED pulse |
| LEDEN | PM0 | GPIO driven from the same timer ISR |
| HBEN | PM1 | Pull-down 100 kΩ |
| TPS_INT | PM2 | GPIO interrupt |
| TEST_BTN | PJ0 | On-board USR_SW1 |
| STATUS_LED | PN1 | On-board LED D1 |
| Network | On-chip Ethernet | MQTT or HTTP status |

Check positions on the LaunchPad headers in the EK-TM4C1294XL user's guide (SPMU365). TM4C analog pins are not 5 V tolerant.

### 6.2 ESP32-DevKitC (WROOM-32)

| Signal | GPIO | Notes |
|---|---|---|
| SDA / SCL | GPIO21 / GPIO22 | Default I2C pins |
| AMUX_BUF | GPIO36 (ADC1_CH0) | Use ADC1 only: ADC2 is unavailable while Wi-Fi runs. Apply eFuse calibration (esp_adc_cali) because the ESP32 ADC is non-linear near the rails |
| LEDEN | GPIO25 | Timed with esp_timer / gptimer |
| HBEN | GPIO26 | Pull-down 100 kΩ |
| TPS_INT | GPIO27 | |
| TEST_BTN | GPIO32 | Internal pull-up (GPIO34 to 39 have none) |
| STATUS_LED | GPIO33 | |

Strapping pins (0, 2, 5, 12, 15) are left unused on purpose.

### 6.3 Raspberry Pi 4

| Signal | GPIO (header pin) | Notes |
|---|---|---|
| SDA / SCL | GPIO2 (3) / GPIO3 (5) | I2C1. Pi already has 1.8 kΩ pull-ups to 3.3 V |
| AMUX_BUF | via **ADS1115** AIN0 at 0x48 | Pi has no ADC. ADS1115 is at most 860 samples/s, so use a longer LED pulse (about 2 to 3 ms) and start the conversion with LEDEN high. Needs bench verification of signal-to-noise |
| ADS1115 ALERT/RDY | GPIO25 (22) | Conversion-ready |
| LEDEN | GPIO17 (11) | |
| HBEN | GPIO27 (13) | Pull-down 100 kΩ |
| TPS_INT | GPIO22 (15) | |
| TEST_BTN | GPIO23 (16) | |
| STATUS_LED | GPIO24 (18) | |
| GND | pin 6 | |

Your Pi currently runs the QNX image for the instrument cluster. That setup stays as it is: either run the detector on QNX through its I2C and GPIO drivers, or use a separate SD card later. Nothing gets reflashed without your go-ahead.

## 7. Power (bench)

- Bench supply into EVM VBAT/PGND: start at 5 V with a 100 mA current limit, then raise the limit only if the horn boost needs it (the guide quotes 600 mA peaks).
- Each host powered from its own USB (Pi from its 5 V 3 A supply).
- All grounds joined at one point near the EVM.
- Later options (not designed yet, depend on your answer): 9 V or 2×AA battery, mains with battery backup. Battery operation favours the ESP32 or an MSP/MSPM0-class MCU over the Pi.

## 8. "Intelligent" detection features

| Feature | Sensors | Purpose |
|---|---|---|
| Dual-ray ratio (blue/IR) | Photo chamber, both LEDs | Small smoke particles scatter blue more than IR; large dust and steam droplets scatter both similarly. The ratio cuts nuisance alarms |
| Clean-air baseline tracking | Photo chamber | Slow drift compensation for dust build-up, plus a "chamber dirty" fault when the baseline drifts too far |
| CO corroboration | CO cell | Smouldering fires produce CO; raises confidence and catches CO on its own |
| Rate-of-rise heat | SHT40 | Fast temperature rise strengthens a fire decision |
| Steam rejection | SHT40 humidity | Fast RH rise with a large-particle ratio points to steam (shower, cooking) |
| VOC trend (optional) | BME688 | Extra feature for a later ML classifier |
| Self-test and supervision | TPS8802 diagnostics, horn feedback, LED current check | Fault chirp if a sensor or the horn fails |
| Watchdog | Host hardware watchdog | Reset on firmware hang; on reset the horn line defaults to off by its pull-down |

Decision logic starts as fixed thresholds with a state machine (NORMAL, PRE-ALARM, ALARM, HUSH, FAULT). An ML model on the Pi or ESP32 can come later, fed by logged data.

## 9. Bill of materials (phase 1 and 2)

| Qty | Part | Purpose |
|---|---|---|
| 1 | TI TPS8802EVM | Smoke/CO front-end, LED drivers, horn driver |
| 1 | One host: EK-TM4C1294XL, ESP32-DevKitC, or the existing Pi 4 | Controller |
| 1 | TI ADS1115 breakout (Pi only) | 16-bit I2C ADC |
| 1 | Photoelectric smoke chamber (salvaged or bought) | Phase 2 optics |
| 1 | 2-terminal electrochemical CO cell (for example Figaro TGS5141; check stock and the TPS8802 CO app note before buying) | CO sensing |
| 1 | 3-terminal piezo horn (from a salvaged alarm, or a 3-terminal piezo disc) | Sounder |
| 1 | Sensirion SHT40 breakout | Temperature and humidity |
| 1 | Bosch BME688 breakout (optional) | VOC |
| 1 | Push button, LED, 330 Ω, 100 kΩ pull-downs, jumper wires, breadboard | Host-side I/O |
| 1 | Bench supply 2 to 15 V with current limit | EVM power |

## 10. Electrical safety rules for this build

- All host lines are 3.3 V. Nothing above 3.3 V goes to a GPIO or ADC pin. AMUX_BUF is referenced to VMCU = 3.3 V, so S1 must be set to 3.3 V before connecting a host.
- VBST and the horn terminals carry boosted voltage: never connect them to a host pin.
- Do not connect the host 3.3 V rail to EVM VMCU.
- Smoke tests only with a smoke-test aerosol or a small smouldering cotton wick in a ventilated area, never near the ceiling alarms of the building.

## 11. Open questions for you

1. Which host do you want to build first, and which exact boards do you own (LaunchPad model, ESP32 module)?
2. Power target: bench only, battery, or mains with battery backup?
3. Connectivity: Ethernet, Wi-Fi/MQTT, phone notification, or none?
4. Do you have, or want to buy, the TPS8802EVM? If not, I can redesign the front-end around discrete parts or the ADPD188BI.
5. Do you have a donor photoelectric alarm for the chamber and horn?

## 12. Test record

| Test | Hardware or simulation | Result |
|---|---|---|
| Firmware core, 76 checks incl. fire/steam/CO scenarios (2026-12-07) | Simulation only | 76/76 pass. See firmware/README.md |
| TM4C1294 board layer | Not built in CCS, not run | Pending |
| Any sensor or horn | No hardware yet | Pending |
