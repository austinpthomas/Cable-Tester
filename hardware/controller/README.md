# Cable Tester · A1 controller carrier

![Labeled 3D assembly view](assembly.svg)

![Component side with front copper in orange and rear copper in blue](layout.svg)

Build two identical carriers. Open **Tester.kicad_pcb** directly in KiCad. The drawing is a routing preview. Use [pins.csv](pins.csv) for the complete connection list and drill positions in mm from the upper left. A dash means unused.

**Bench prototype only. Never connect J1 to a powered cable, switch or injector.** A1 breaks out the low-voltage side of the cable interface. It contains no PoE protection, rectifiers, sensing dividers, jack, battery regulator or power latch. The firmware lockout cannot protect pins against electrical exposure. R1–R8 limit contention during logic testing only.

## Assembly per unit

|Ref|Quantity and part|
|---|---|
|J2, J3|2 × 19-position single-row female sockets, 2.54 mm pitch, 25.40 mm row separation|
|U1 (socketed)|1 × [ESP32-DevKitC V4 WROOM](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html), USB toward lower edge|
|R1–R8|8 × 1 kΩ 1/4 W axial resistors, 7.62 mm lead spacing, body ≤6.3 mm|
|J1|1 × 8-position 2.54 mm straight header|
|J4, J6, J7|3 × 4-position 2.54 mm straight headers|
|J5|1 × 2-position 2.54 mm straight header|
|Off board|3.3 V SSD1306 I²C display at 0x3C with pull-ups to 3.3 V, momentary normally open button|

Two copper layers, 63.50 × 60.96 mm, nominal 1.6 mm FR4. Use case edge supports. Verify actual socket pitch, pin order, antenna clearance and USB access with a 1:1 print before ordering. No enclosure or mounting pattern was supplied.

## Wiring from component side

J1 starts at the **bottom** and counts upward. J6 counts left to right. All other connectors count down from the top. Header labels sit beside pin 1.

|Connector|Pins in order|
|---|---|
|J1 logic interface|L1 through L8 via R1 through R8 to GPIO 13, 14, 27, 26, 25, 4, 18, 19 respectively|
|J4 OLED|GND, 3V3, SCL (22), SDA (21)|
|J5 button|KEY (23), GND|
|J6 sensing|GND, Mode A (34), Mode B (35), active-low plug detect (33)|
|J7 external latch|GND, KEY (same as J5), active-high HOLD (32), regulated 5 V input|

J6 expects conditioned analog outputs matching the firmware's 19:1 scaling. Keep the analog inputs defined during tests. The external latch must accept a ground closure to start and keep KEY within 3.3 V logic levels. Never apply a cell directly to J7. Use one supply only. Disconnect J7 before attaching USB.

## Bring-up and remaining work

1. Run KiCad DRC before fabrication. Compare the PCB against the pin table and check the bare board for shorts before fitting the ESP32. No schematic or manufacturing files are included.
2. Leave J1 and J7 disconnected. Tie J6 pins 2 and 3 to ground with jumpers for simulated zero voltage. Power via USB and hold J5 closed through startup. Check display and button operation. The USB supply bypasses shutdown.
3. For a logic-only test, connect two boards with a common ground and straight-through J1 jumpers. Ground J6 pin 4 on both to simulate seated plugs. Try an open and a swapped pair. Remove the simulation jumpers before fitting any sensing electronics.
4. Before field use, design and validate a separate protected bidirectional interface with both PoE polarities, power-off protection, Mode A/B sensing and plug detection. Verify the signal return path between floating battery units, pulse thresholds and split-pair timing. A common-ground bench test cannot establish those results.

The routing generator checked all 76 pad positions for net connectivity and estimated 0.26 mm minimum different-net copper spacing on its grid. Native KiCad DRC, mechanical fit and hardware operation remain unverified.
