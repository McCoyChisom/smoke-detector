# Shopping list for the bench build

Check stock and prices on the day you order (Mouser, DigiKey, Farnell, or TI store for the EVM).

| Need | Part | Why | Notes |
|---|---|---|---|
| Must | TI **TPS8802EVM** | Smoke/CO front-end, LED drivers, horn driver | Has IR LED, blue LED and photodiode on board. No chamber or CO cell included |
| Must (skip if owned) | TI **EK-TM4C1294XL** LaunchPad | Controller | Includes the USB debugger for CCS |
| Must | **SHT40** breakout board (3.3 V, I2C) | Temperature and humidity for heat and steam checks | Any SHT40 breakout with 3.3 V logic works |
| Must | 3-terminal piezo horn | Alarm sound | Easiest from a donor smoke alarm |
| Must | Bench power supply, adjustable, with current limit | Powers the EVM (2 to 15 V) | Start at 5 V, 100 mA limit |
| Must | Jumper wires (female-female and male-female), 2 x 100 kΩ resistors, breadboard | Wiring, HBEN pull-down | |
| Recommended | Cheap **photoelectric** smoke alarm to take apart | Smoke chamber (phase 2) | Must say photoelectric/optical, not ionisation |
| Recommended | 2-terminal electrochemical CO cell | CO sensing | Check that it suits the TPS8802 CO amplifier (TI app notes) before buying |
| Later | Smoke-detector test aerosol | Safe smoke testing | Use outdoors or in a ventilated box |
