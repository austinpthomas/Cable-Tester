# Cable tester B1 • headerless engineering draft

**Do not order, populate, connect to a battery, or plug into a network.** This is a design review package. Neither electrical safety nor PoE interoperability has been demonstrated. The firmware on main is incompatible. No production exports are supplied.

![B1 assembly study](assembly.svg)

The 96 × 142 mm board is a first placement for both handhelds. All electronics are soldered. The protected single-cell pouch sits in the enclosure and has three leads soldered to BT1. There are no pin headers. The illustration projects front traces and component locations from the board, with approximate bodies, an illustrative display and no battery. No enclosure constraints were supplied.

## Review files

- **Tester-B1.kicad_pcb** contains four routed layers and embedded pad geometry. Keep it separate from the A1 carrier.
- **Tester-B1.sch** and **Tester-B1-cache.lib** are a legacy KiCad pin-level schematic pair. Open together and import into a separate project for review. Twelve groups use local net labels on one sheet. The generated passive symbols describe connectivity only. Repeated pad numbers share a schematic pin. Assign verified symbols and electrical types before ERC. The B1 footprint identifiers refer to embedded board patterns. Do not update from a library without mapping them.
- [BOM](bom.csv), [top placement in mm](placement.csv), [pad list](connections.csv). These are draft engineering tables, insufficient for purchasing or machine placement.
- Run `node verify.cjs` here to check the original board against the pad list. It follows track centerlines and plated holes at 0.125 mm grid points. The parser expects this exact generated syntax. Rerun KiCad DRC on any re-save.

## Circuit intent

|Section|Design choice|
|---|---|
|U1, DS1, SW1|Direct ESP32-WROOM-32E, 30-contact soldered SSD1306 flex and one power/test key. HOLD sustains RUN after the button is released.|
|J2, U2|USB-C with two CC pull-downs, CH340C and DTR/RTS reset network. The UART shares switched power. Verify enumeration and boot while holding the key.|
|BT1, U3–U5|Protected 1200 mAh 1S 4.2 V pack with compatible 10 kΩ NTC. BQ24074 power path, nominal ~300 mA charge target, MAX17048 gauge and TPS63031 3.3 V converter. Check cell approval, NTC curve, current budget, timer, thermal foldback and USB current entitlement before use.|
|J1, K1–K8|Direct 8P8C contacts, normally open PhotoMOS switches, resistors and clamp pairs. The clamps return to the logic rails. They do not guarantee protection from a late voltage step or backfeed.|
|U7, U8|Each group of four conductors feeds a diode network and a separate AMC3330 differential measurement. A covers 1,2,3,6 and B covers 4,5,7,8. Nominal 67:1 divider with gain 2 gives 33.5 V per volt of differential output before bridge correction.|
|K9–K12, U9|Select one rectified input at a time into a TPS2378 with 24.9 kΩ detection and 1.27 kΩ Class 0 selection. The battery runs the tester. PoE is only a test stimulus. Four parallel 12 kΩ resistors target a 3 kΩ hold load, about 1.08 W total at 57 V before losses. Verify hot resistance, MPS, inrush and derating.|
|U6, U10|One-of-four request decoder, USB inhibit and analog veto on the continuity bank. This logic does not establish safe relay sequencing, single-fault protection or galvanic isolation of the whole instrument.|

A switch response is a Class 0 power request on the selected pairset. It cannot certify wattage, determine every PSE type, or negotiate simultaneous four-pair high power. Separate A and B observations need separate timestamps. Never infer a dead port from a failed request.

## Firmware changes required before bench work

- GPIO33 is ENABLE in B1. The selected jack has no insertion contact. Remove the old active-low jack polling and automatic plug trigger. Start from the button. GPIO16 is SEL0 and 17 is SEL1. With ENABLE low all banks should be off. With it high, codes 00, 01, 10 and 11 select idle, A request, B request and continuity respectively. Boot disabled. Force disable before any select change and wait for measured relay release and discharge before rearming. Disable on stale measurements, exceptions, USB presence and shutdown.
- Use calibrated differential ADC readings on GPIO34 minus 36 and 35 minus 39. Discard the A1 19:1 scaling. Validate the bridge drop, ADC headroom, open inputs, propagation delays and comparator threshold across supply and temperature. Never enter continuity solely on a low reading.
- Retain wire order 13, 14, 27, 26, 25, 4, 18, 19. Replace the all-high start pulse in src/cable_tester.cpp. Two floating ends need a return conductor. Rework biasing and sensing for the series resistance and external pull-downs. Prove start, echo, shorts and opens across cable lengths with independent battery grounds. A single surviving conductor cannot provide a complete DC path. Report inconclusive where appropriate.
- Retain HOLD 32, KEY 23, SDA 21 and SCL 22. Read the MAX17048 at 0x36 for state of charge and update the OLED outside pulse windows. The screen in the illustration is a mockup.

## Release blockers

1. Verify every pin and land pattern against the ordered suffix, especially the 30-pin panel and flex orientation, charger and regulator exposed pads, gauge, relay lead spans, protection diodes and 100 V capacitor. Review mask, paste apertures, component courtyards, case mounting, antenna and battery clearance. No exact pack or panel has been qualified.
2. Rework the preliminary grid routing for continuous reference planes, converter current loops, thermal copper and vias, antenna keepout and a controlled USB pair. The four layers currently carry point-to-point tracks. A successful connectivity check does not qualify their impedance or ampacity.
3. Review creepage, clearance, insulation, surge/ESD paths and fault energy on all layers. Inspect the direct continuity path under powered hot-plug, clamp injection into an unpowered rail, common-mode faults, crossed pairsets and USB attachment. Add independent fail-safe protection as required. The USB inhibit is not an isolation barrier.
4. Perform native KiCad import, net comparison, ERC, DRC and component fit review. Then independently validate the low-voltage sections on current-limited fixtures before any qualified PoE bench testing. No KiCad binary or physical fixtures were available for this draft.

## Design references

[ESP32-WROOM-32E](https://www.espressif.com/sites/default/files/documentation/esp32-wroom-32e_esp32-wroom-32ue_datasheet_en_0.pdf) · [TPS2378](https://www.ti.com/lit/ds/symlink/tps2378.pdf) · [AMC3330](https://www.ti.com/lit/ds/symlink/amc3330.pdf) · [AQY214S](https://industry.panasonic.com/global/en/products/control/relay/photomos/number/aqy214s) · [BQ24074](https://www.ti.com/lit/ds/symlink/bq24074.pdf) · [MAX17048](https://www.analog.com/media/en/technical-documentation/data-sheets/max17048-max17049.pdf) · [TPS63031](https://www.ti.com/lit/ds/symlink/tps63031.pdf)

Several embedded pad and courtyard patterns were adapted from [KiCad's footprint library](https://github.com/KiCad/kicad-footprints) by KiCad library contributors under [CC BY-SA 4.0 with the KiCad library exception](https://www.kicad.org/libraries/license/). Graphics and models were omitted and nets assigned for this design. Custom patterns remain provisional.
