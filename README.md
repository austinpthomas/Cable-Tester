# ESP32 Ethernet cable and PoE tester

Two identical handhelds test a copper Ethernet cable and check for live PoE. Each unit is an ESP-WROOM-32 dev board, a 0.96 inch SSD1306 OLED, one button, a jack-detect switch, and a battery power latch. The ends talk only over the eight cable conductors. There is no Wi-Fi or Bluetooth link.

Both units run this same firmware and spend idle time in **Listening**. A scan has one **Active Sender** and one **Far-End Receiver**.

## Build and flash

```bash
pio run -e esp32dev
pio run -e esp32dev -t upload
pio device monitor
```

Host checks for the wiremap classifier and the state machine:

```bash
pio test -e native
```

## Pin map

| Function | GPIO | Notes |
| --- | --- | --- |
| OLED SDA / SCL | 21 / 22 | I2C address `0x3C` |
| PoE Mode A / Mode B | 34 / 35 | ADC1, input only |
| Button | 23 | To GND, internal pull-up |
| Power hold | 32 | Active high, asserted in `initVariant()` |
| Jack detect | 33 | Active low, internal pull-up |
| RJ45 pins 1-8 | 13, 14, 27, 26, 25, 4, 18, 19 | Bidirectional continuity nets |

GPIO 16 and 17 stay free. Strapping pins, USB serial pins, and GPIO 34-39 are not used as cable drivers.

## Power and button

The button powers the rail while it is held. Firmware asserts `PIN_POWER_HOLD` immediately, then requires the button to stay down for `POWER_ON_HOLD_MS`. Releasing early drops the latch.

While the unit is on:

- A click shorter than `SHORT_CLICK_MS` wakes the OLED and redraws the latched status. It does not start a scan.
- A press released after `SHORT_CLICK_MS` and before `POWER_OFF_HOLD_MS` starts a test, but only after a PoE check.
- Holding for `POWER_OFF_HOLD_MS` disables the continuity pins, shows a shutdown screen, and releases the power-hold GPIO.

The OLED sleeps after `SCREEN_WAKE_MS` in Listening. A previous wiremap stays latched until this unit starts a new scan or the far end sends a fresh one.

## PoE safety

Mode A covers pairs 1-2 and 3-6. Mode B covers pairs 4-5 and 7-8. The divider ratio in `include/config.h` must keep the ADC pin at or below 3.3 V at the highest PoE voltage the hardware will see. The example ratio `19.0` matches 180 kOhm over 10 kOhm.

A PoE sample above `POE_THRESHOLD_V` locks all eight continuity pins as floating inputs. The OLED shows `POE LIVE`, the live mode or 4-pair indication, and the scaled voltages. This check runs after every jack-detect settle and again immediately before a sender scan. Continuity pulses are not sent while that lockout is active.

## Scan behavior

1. Listening: pins are inputs. The unit watches the jack, the button, PoE voltage, and incoming pulses.
2. A seated jack, or a start press, arms the sender only if PoE is clear. The unit listens briefly so the other end can claim the cable.
3. The sender pulses each conductor, the receiver echoes in pin-number time slots, and both ends classify opens, shorts, swaps, straight-through, and crossover maps.
4. If the DC map is otherwise good, a pair discharge-time comparison can flag a split pair. That check is best-effort and depends on cable length and the series protection parts.
5. The sender stays in the timed window for `TEST_WINDOW_MS`, then returns to Listening.

## Hardware notes

Put series resistance and clamping on each RJ45 GPIO. Keep the PoE dividers on ADC1 only. The power latch should hold the 3.7 V rail through a regulator, with the button able to power the board before the hold GPIO is asserted. Confirm `POWER_HOLD_ACTIVE_HIGH` and `JACK_ACTIVE_LOW` against the actual latch and jack switch.

The matching PCB is in `hardware/`. It uses the pin map and the 19.0 divider ratio above. See `hardware/README.md` for the power latch, PoE isolation switches, and the current fabrication status.
