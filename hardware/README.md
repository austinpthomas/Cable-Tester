# Cable tester PCB

Two identical boards run the firmware in this repository. Each board is one end of the tester.

The schematic netlist matches `include/pins.h`:

| Function | GPIO | Board net |
| --- | --- | --- |
| OLED SDA / SCL | 21 / 22 | OLED header, 4.7 kOhm pull-ups |
| PoE Mode A / Mode B | 34 / 35 | `POE_A_ADC` / `POE_B_ADC` |
| Button | 23 | `BTN`, switch to GND |
| Power hold | 32 | high keeps the high-side latch closed |
| Jack detect | 33 | switch to GND when the plug is seated |
| RJ45 pins 1-8 | 13, 14, 27, 26, 25, 4, 18, 19 | continuity nets through 1.00 kOhm |

## What the board adds around that firmware

- ESP32-WROOM-32, CH340C, and the usual DTR/RTS auto-reset pair so `pio run -e esp32dev -t upload` can flash over USB-C.
- BQ24075 power path from USB-C to a 1S LiPo, then an AP2112K-3.3 regulator.
- The button powers the regulator while it is held. GPIO32 holds the latch after boot. USB also holds the regulator on, so the board can be flashed with the cable attached.
- Each RJ45 pin has a 1.80 MOhm / 100 kOhm divider. That ratio is 19.0, the value already in `include/config.h`. Mode A and Mode B magnitudes are formed with MCP6004 stages and land on ADC1.
- A LM393 opens the eight AQY210S PhotoMOS switches when either PoE mode is above about 8.5 V. The switches stay open while the board is unpowered. Firmware still samples PoE and locks the GPIOs.
- AQY210S is a 350 V PhotoMOS in the same SOP-4 footprint as the 60 V AQY212S. Continuity current is far below its 120 mA rating.
- BAT54S clamps sit on the GPIO side of the 1.00 kOhm series resistors. SMAJ70CA parts sit on the jack side and do not conduct at 57 V.
- The jack-detect switch is a separate 6 mm switch beside the RJ45. The enclosure or a small lever has to let the plug hold that switch closed.

Use a protected 1S LiPo, or a cell whose protection is already in the pack. The BQ24075 TS pin is fitted with 10 kOhm to GND, which stands in for a 10 kOhm NTC at room temperature. Replace that resistor with the pack thermistor if the cell has one.

Charge current is set by the 3.01 kOhm ISET resistor, about 300 mA. EN1 is high and EN2 is low, so the input limit is the USB 500 mA mode.

## Files

- `cable-tester/cable-tester.kicad_sch` schematic
- `cable-tester/cable-tester.kicad_pcb` placed board with routed copper and filled ground pours
- `cable-tester/bom.csv` bill of materials
- `cable-tester/gerbers/` fabrication plots and drill file
- `cable-tester/drc.rpt` latest KiCad DRC report
- `cable-tester/preview/` schematic and board plots

Regenerate with KiCad 7 libraries installed:

```bash
python3 hardware/tools/build_design.py
python3 hardware/tools/build_pcb.py
```

## Fabrication status

This revision is a routed prototype, not a released fab package. The latest DRC still reports unconnected items, clearance errors, and silkscreen overlaps. Do not order boards from these Gerbers until those errors are cleared and the first assembled pair has been checked with a current-limited PoE source.

The jack switch, OLED header order `GND, 3V3, SCL, SDA`, and the divider reading should be confirmed on the first boards. Split-pair timing still depends on the series parts, as the firmware notes already say.
