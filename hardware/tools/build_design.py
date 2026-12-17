#!/usr/bin/env python3
"""Build the cable-tester KiCad schematic, PCB, and fabrication outputs.

The circuit follows the pin map and thresholds in include/pins.h and
include/config.h. Firmware is unchanged.
"""

from __future__ import annotations

import csv
import json
import math
import os
import subprocess
import uuid
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "cable-tester"
SYM_DIR = Path("/usr/share/kicad/symbols")
FP_DIR = Path("/usr/share/kicad/footprints")

BOARD_W = 168.0
BOARD_H = 98.0


def uid() -> str:
    return str(uuid.uuid4())


def extract_symbol(lib_text: str, name: str) -> str:
    key = f'(symbol "{name}"'
    start = lib_text.find(key)
    if start < 0:
        raise KeyError(name)
    depth = 0
    for i in range(start, len(lib_text)):
        if lib_text[i] == "(":
            depth += 1
        elif lib_text[i] == ")":
            depth -= 1
            if depth == 0:
                return lib_text[start : i + 1]
    raise RuntimeError(name)


def load_lib(lib: str) -> str:
    return (SYM_DIR / f"{lib}.kicad_sym").read_text()


class SymbolDB:
    def __init__(self) -> None:
        self.cache: dict[tuple[str, str], dict] = {}
        self.raw: dict[tuple[str, str], str] = {}

    def get(self, lib: str, name: str) -> dict:
        key = (lib, name)
        if key not in self.cache:
            text = load_lib(lib)
            body = extract_symbol(text, name)
            extends = None
            marker = '(extends "'
            if marker in body.split("(symbol", 2)[1][:400]:
                extends = body.split(marker, 1)[1].split('"', 1)[0]
            source_name = extends or name
            source = extract_symbol(text, source_name) if extends else body
            self.raw[key] = body
            if extends:
                self.raw[(lib, extends)] = source
            self.cache[key] = {
                "lib": lib,
                "name": name,
                "extends": extends,
                "pins": parse_pins(source, source_name),
            }
        return self.cache[key]

    def embedded(self, lib: str, name: str) -> list[str]:
        info = self.get(lib, name)
        if not info["extends"]:
            body = self.raw[(lib, name)]
            return [body.replace(f'(symbol "{name}"', f'(symbol "{lib}:{name}"', 1)]
        parent = self.raw[(lib, info["extends"])]
        child = self.raw[(lib, name)]
        flat = parent.replace(f'(symbol "{info["extends"]}"', f'(symbol "{lib}:{name}"', 1)
        flat = flat.replace(f'(symbol "{info["extends"]}_', f'(symbol "{name}_')
        for prop in ("Value", "Footprint", "Datasheet", "ki_keywords", "ki_description", "ki_fp_filters"):
            child_prop = _property_block(child, prop)
            if child_prop:
                flat = _replace_property(flat, prop, child_prop)
        return [flat]


def _property_block(symbol_text: str, prop: str) -> str | None:
    key = f'(property "{prop}"'
    start = symbol_text.find(key)
    if start < 0:
        return None
    depth = 0
    for i in range(start, len(symbol_text)):
        if symbol_text[i] == "(":
            depth += 1
        elif symbol_text[i] == ")":
            depth -= 1
            if depth == 0:
                return symbol_text[start : i + 1]
    return None


def _replace_property(symbol_text: str, prop: str, replacement: str) -> str:
    current = _property_block(symbol_text, prop)
    if not current:
        return symbol_text
    return symbol_text.replace(current, replacement, 1)


def parse_pins(symbol_text: str, symbol_name: str) -> list[dict]:
    pins = []
    # Unit blocks are named "<symbol>_<unit>_<style>".
    token = f'(symbol "{symbol_name}_'
    idx = 0
    while True:
        start = symbol_text.find(token, idx)
        if start < 0:
            break
        name_end = symbol_text.find('"', start + len(token))
        unit_style = symbol_text[start + len(token) : name_end]
        unit = int(unit_style.split("_")[0])
        depth = 0
        end = start
        for i in range(start, len(symbol_text)):
            if symbol_text[i] == "(":
                depth += 1
            elif symbol_text[i] == ")":
                depth -= 1
                if depth == 0:
                    end = i + 1
                    break
        block = symbol_text[start:end]
        cursor = 0
        while True:
            p = block.find("(pin ", cursor)
            if p < 0:
                break
            depth = 0
            for i in range(p, len(block)):
                if block[i] == "(":
                    depth += 1
                elif block[i] == ")":
                    depth -= 1
                    if depth == 0:
                        pin_block = block[p : i + 1]
                        break
            at = pin_block.split("(at ", 1)[1].split(")", 1)[0].split()
            number = pin_block.split('(number "', 1)[1].split('"', 1)[0]
            pins.append(
                {
                    "unit": unit,
                    "number": number,
                    "x": float(at[0]),
                    "y": float(at[1]),
                    "angle": int(float(at[2])),
                }
            )
            cursor = p + 4
        idx = end
    return pins


# Custom PhotoMOS symbol. Pins match Panasonic GU SOP-4:
# 1 LED anode, 2 LED cathode, 3 and 4 load contacts.
AQY_SYMBOL = r'''
(symbol "AQY210S" (pin_names (offset 0.254)) (in_bom yes) (on_board yes)
  (property "Reference" "U" (at 0 6.35 0) (effects (font (size 1.27 1.27))))
  (property "Value" "AQY210S" (at 0 -6.35 0) (effects (font (size 1.27 1.27))))
  (property "Footprint" "OptoDevice:Panasonic_APV-AQY_SSOP-4_4.45x2.65mm_P1.27mm" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))
  (property "Datasheet" "https://industry.panasonic.com/ac/cdn/e/control/relay/photomos/catalog/semi_eng_gu1a_aqy21_s.pdf" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))
  (property "ki_description" "350 V PhotoMOS, SOP-4, pin-compatible with AQY212S" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))
  (symbol "AQY210S_0_1"
    (rectangle (start -5.08 5.08) (end 5.08 -5.08) (stroke (width 0.254) (type default)) (fill (type background)))
    (polyline (pts (xy -3.81 1.27) (xy -3.81 -1.27) (xy -1.27 0) (xy -3.81 1.27)) (stroke (width 0.254) (type default)) (fill (type none)))
    (polyline (pts (xy -1.27 1.27) (xy -1.27 -1.27)) (stroke (width 0.254) (type default)) (fill (type none)))
    (polyline (pts (xy 1.27 2.54) (xy 3.81 2.54)) (stroke (width 0.254) (type default)) (fill (type none)))
    (polyline (pts (xy 1.27 -2.54) (xy 3.81 -2.54)) (stroke (width 0.254) (type default)) (fill (type none)))
  )
  (symbol "AQY210S_1_1"
    (pin passive line (at -7.62 2.54 0) (length 2.54) (name "A" (effects (font (size 1.27 1.27)))) (number "1" (effects (font (size 1.27 1.27)))))
    (pin passive line (at -7.62 -2.54 0) (length 2.54) (name "K" (effects (font (size 1.27 1.27)))) (number "2" (effects (font (size 1.27 1.27)))))
    (pin passive line (at 7.62 -2.54 180) (length 2.54) (name "LOAD" (effects (font (size 1.27 1.27)))) (number "3" (effects (font (size 1.27 1.27)))))
    (pin passive line (at 7.62 2.54 180) (length 2.54) (name "LOAD" (effects (font (size 1.27 1.27)))) (number "4" (effects (font (size 1.27 1.27)))))
  )
)
'''


class Design:
    def __init__(self) -> None:
        self.db = SymbolDB()
        self.parts: list[dict] = []
        self.nets: dict[str, str] = {}  # "REF.PIN" -> net
        self.ncs: set[str] = set()

    def add(self, ref, lib, name, value, footprint, x, y, pins, unit=1, rot=0):
        self.parts.append(
            {
                "ref": ref,
                "lib": lib,
                "name": name,
                "value": value,
                "footprint": footprint,
                "x": x,
                "y": y,
                "unit": unit,
                "rot": rot,
                "pins": pins,
            }
        )
        for pin, net in pins.items():
            if net is None:
                self.ncs.add(f"{ref}.{pin}")
            else:
                self.nets[f"{ref}.{pin}"] = net

    def r(self, ref, value, a, b, x, y, fp="Resistor_SMD:R_0603_1608Metric"):
        self.add(ref, "Device", "R", value, fp, x, y, {"1": a, "2": b})

    def c(self, ref, value, a, b, x, y, fp="Capacitor_SMD:C_0603_1608Metric"):
        self.add(ref, "Device", "C", value, fp, x, y, {"1": a, "2": b})


def build() -> Design:
    d = Design()
    # Schematic coordinates are assigned later from a compact grid.
    # Electrical connectivity is defined here.

    # --- Power input, charger, regulator, latch ---
    d.add("J2", "Connector", "USB_C_Receptacle_USB2.0_16P", "USB-C",
          "Connector_USB:USB_C_Receptacle_HRO_TYPE-C-31-M-12", 0, 0, {
              "A1": "GND", "A12": "GND", "B1": "GND", "B12": "GND", "S1": "GND",
              "A4": "VBUS", "A9": "VBUS", "B4": "VBUS", "B9": "VBUS",
              "A5": "CC1", "B5": "CC2",
              "A6": "USB_DP", "B6": "USB_DP", "A7": "USB_DN", "B7": "USB_DN",
              "A8": None, "B8": None,
          })
    d.add("F1", "Device", "Polyfuse", "1A", "Fuse:Fuse_1206_3216Metric", 0, 0, {"1": "VBUS", "2": "VBUS_F"})
    d.r("R1", "5.1k", "CC1", "GND", 0, 0)
    d.r("R2", "5.1k", "CC2", "GND", 0, 0)
    d.add("D1", "Power_Protection", "USBLC6-2SC6", "USBLC6-2SC6",
          "Package_TO_SOT_SMD:SOT-23-6", 0, 0, {
              "1": "USB_DP", "6": "USB_DP", "3": "USB_DN", "4": "USB_DN",
              "2": "GND", "5": "VBUS_F",
          })
    d.add("J3", "Connector_Generic", "Conn_01x02", "LiPo",
          "Connector_JST:JST_PH_S2B-PH-K_1x02_P2.00mm_Horizontal", 0, 0, {"1": "VBAT", "2": "GND"})
    d.add("U3", "Battery_Management", "BQ24075RGT", "BQ24075RGT",
          "Package_DFN_QFN:VQFN-16-1EP_3x3mm_P0.5mm_EP1.6x1.6mm", 0, 0, {
              "1": "TS", "2": "VBAT", "3": "VBAT", "4": "GND",
              "5": "GND", "6": "VSYS", "7": "PGOOD", "8": "GND",
              "9": "CHG", "10": "VSYS", "11": "VSYS", "12": "ILIM",
              "13": "VBUS_F", "14": None, "15": "GND", "16": "ISET", "17": "GND",
          })
    d.r("R3", "10k", "TS", "GND", 0, 0)
    d.r("R4", "3.01k", "ISET", "GND", 0, 0)
    d.r("R5", "3.09k", "ILIM", "GND", 0, 0)
    d.r("R6", "1k", "VSYS", "CHG_LED_A", 0, 0)
    d.add("LED1", "Device", "LED", "CHG", "LED_SMD:LED_0603_1608Metric", 0, 0, {"1": "CHG", "2": "CHG_LED_A"})
    d.r("R7", "100k", "PGOOD", "VSYS", 0, 0)
    d.c("C1", "10u", "VBUS_F", "GND", 0, 0, "Capacitor_SMD:C_0805_2012Metric")
    d.c("C2", "10u", "VSYS", "GND", 0, 0, "Capacitor_SMD:C_0805_2012Metric")
    d.c("C3", "10u", "VBAT", "GND", 0, 0, "Capacitor_SMD:C_0805_2012Metric")

    d.add("Q1", "Transistor_FET", "AO3401A", "AO3401A", "Package_TO_SOT_SMD:SOT-23", 0, 0,
          {"1": "PWR_GATE", "2": "VSYS", "3": "VREG_IN"})
    d.r("R8", "100k", "PWR_GATE", "VSYS", 0, 0)
    d.add("D2", "Device", "D_Schottky", "BAT54", "Diode_SMD:D_SOD-123", 0, 0, {"1": "BTN", "2": "PWR_GATE"})
    d.add("Q2", "Transistor_FET", "2N7002", "2N7002", "Package_TO_SOT_SMD:SOT-23", 0, 0,
          {"1": "HOLD_G", "2": "GND", "3": "PWR_GATE"})
    d.r("R9", "10k", "GPIO32", "HOLD_G", 0, 0)
    d.r("R10", "100k", "HOLD_G", "GND", 0, 0)
    d.add("Q3", "Transistor_FET", "2N7002", "2N7002", "Package_TO_SOT_SMD:SOT-23", 0, 0,
          {"1": "USB_G", "2": "GND", "3": "PWR_GATE"})
    d.r("R11", "100k", "VBUS_F", "USB_G", 0, 0)
    d.r("R12", "100k", "USB_G", "GND", 0, 0)

    d.add("U4", "Regulator_Linear", "AP2112K-3.3", "AP2112K-3.3",
          "Package_TO_SOT_SMD:SOT-23-5", 0, 0, {
              "1": "VREG_IN", "2": "GND", "3": "VREG_IN", "4": None, "5": "+3V3",
          })
    d.c("C4", "1u", "VREG_IN", "GND", 0, 0)
    d.c("C5", "1u", "+3V3", "GND", 0, 0)
    d.c("C6", "10u", "+3V3", "GND", 0, 0, "Capacitor_SMD:C_0805_2012Metric")
    d.r("R13", "1k", "+3V3", "PWR_LED_A", 0, 0)
    d.add("LED2", "Device", "LED", "PWR", "LED_SMD:LED_0603_1608Metric", 0, 0, {"1": "GND", "2": "PWR_LED_A"})

    # --- ESP32, USB serial, auto-reset ---
    esp_pins = {
        "1": "GND", "15": "GND", "38": "GND", "39": "GND", "2": "+3V3",
        "3": "EN",
        "4": None, "5": None,
        "6": "POE_A_ADC", "7": "POE_B_ADC",
        "8": "GPIO32", "9": "GPIO33",
        "10": "GPIO25", "11": "GPIO26", "12": "GPIO27", "13": "GPIO14",
        "14": None,  # GPIO12 strap
        "16": "GPIO13",
        "17": None, "18": None, "19": None, "20": None, "21": None, "22": None,
        "23": None,  # GPIO15 strap
        "24": None,  # GPIO2 strap, keep floating for download
        "25": "GPIO0",
        "26": "GPIO4",
        "27": "GPIO16", "28": "GPIO17",
        "29": None,  # GPIO5 strap
        "30": "GPIO18", "31": "GPIO19",
        "32": None,
        "33": "GPIO21",
        "34": "U0RXD", "35": "U0TXD",
        "36": "GPIO22", "37": "BTN",
    }
    d.add("U1", "RF_Module", "ESP32-WROOM-32", "ESP32-WROOM-32",
          "RF_Module:ESP32-WROOM-32", 0, 0, esp_pins)
    d.c("C7", "100n", "+3V3", "GND", 0, 0)
    d.c("C8", "10u", "+3V3", "GND", 0, 0, "Capacitor_SMD:C_0805_2012Metric")
    d.r("R14", "10k", "EN", "+3V3", 0, 0)
    d.c("C9", "1u", "EN", "GND", 0, 0)
    d.r("R15", "10k", "GPIO0", "+3V3", 0, 0)
    d.add("SW3", "Switch", "SW_Push", "RESET", "Button_Switch_SMD:SW_SPST_B3U-1000P", 0, 0,
          {"1": "EN", "2": "GND"})
    d.add("SW4", "Switch", "SW_Push", "BOOT", "Button_Switch_SMD:SW_SPST_B3U-1000P", 0, 0,
          {"1": "GPIO0", "2": "GND"})

    d.add("U2", "Interface_USB", "CH340C", "CH340C",
          "Package_SO:SOIC-16_3.9x9.9mm_P1.27mm", 0, 0, {
              "1": "GND", "16": "+3V3", "4": "+3V3",
              "2": "U0RXD", "3": "U0TXD",
              "5": "USB_DP", "6": "USB_DN",
              "13": "DTR", "14": "RTS",
              "7": None, "8": None, "9": None, "10": None, "11": None, "12": None, "15": None,
          })
    d.c("C10", "100n", "+3V3", "GND", 0, 0)
    d.add("Q4", "Transistor_BJT", "MMBT3904", "MMBT3904", "Package_TO_SOT_SMD:SOT-23", 0, 0,
          {"1": "Q4B", "2": "RTS", "3": "EN"})
    d.add("Q5", "Transistor_BJT", "MMBT3904", "MMBT3904", "Package_TO_SOT_SMD:SOT-23", 0, 0,
          {"1": "Q5B", "2": "DTR", "3": "GPIO0"})
    d.r("R16", "10k", "DTR", "Q4B", 0, 0)
    d.r("R17", "10k", "RTS", "Q5B", 0, 0)

    d.add("SW1", "Switch", "SW_Push", "BUTTON", "Button_Switch_THT:SW_PUSH_1P1T_6x3.5mm_H5.0_APEM_MJTP1250", 0, 0,
          {"1": "BTN", "2": "GND"})
    d.add("SW2", "Switch", "SW_Push", "JACK", "Button_Switch_THT:SW_PUSH_1P1T_6x3.5mm_H5.0_APEM_MJTP1250", 0, 0,
          {"1": "GPIO33", "2": "GND"})

    d.add("J4", "Connector_Generic", "Conn_01x04", "OLED",
          "Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical", 0, 0,
          {"1": "GND", "2": "+3V3", "3": "GPIO22", "4": "GPIO21"})
    d.r("R18", "4.7k", "GPIO21", "+3V3", 0, 0)
    d.r("R19", "4.7k", "GPIO22", "+3V3", 0, 0)
    d.add("J5", "Connector_Generic", "Conn_01x04", "DEBUG",
          "Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical", 0, 0,
          {"1": "+3V3", "2": "GND", "3": "GPIO16", "4": "GPIO17"})

    # --- RJ45, PoE sense, continuity isolation ---
    d.add("J1", "Connector", "RJ45_Shielded", "RJ45",
          "Connector_RJ:RJ45_Amphenol_RJHSE5380", 0, 0, {
              "1": "RJ1", "2": "RJ2", "3": "RJ3", "4": "RJ4",
              "5": "RJ5", "6": "RJ6", "7": "RJ7", "8": "RJ8", "SH": "GND",
          })

    gpio = {1: "GPIO13", 2: "GPIO14", 3: "GPIO27", 4: "GPIO26",
            5: "GPIO25", 6: "GPIO4", 7: "GPIO18", 8: "GPIO19"}
    for pin in range(1, 9):
        d.add(f"TVS{pin}", "Device", "D_TVS", "SMAJ70CA", "Diode_SMD:D_SMA", 0, 0,
              {"1": f"RJ{pin}", "2": "GND"})
        d.r(f"RD{pin}", "1.80M", f"RJ{pin}", f"DIV{pin}", 0, 0, "Resistor_SMD:R_1206_3216Metric")
        d.r(f"RB{pin}", "100k", f"DIV{pin}", "GND", 0, 0)
        d.add(f"K{pin}", "cable_tester", "AQY210S", "AQY210S",
              "OptoDevice:Panasonic_APV-AQY_SSOP-4_4.45x2.65mm_P1.27mm", 0, 0, {
                  "1": f"LED{pin}_A", "2": "LED_K", "3": f"CONT{pin}", "4": f"RJ{pin}",
              })
        d.r(f"RL{pin}", "390", "+3V3", f"LED{pin}_A", 0, 0)
        d.r(f"RS{pin}", "1.00k", f"CONT{pin}", gpio[pin], 0, 0)
        d.add(f"DC{pin}", "Diode", "BAT54S", "BAT54S", "Package_TO_SOT_SMD:SOT-23", 0, 0,
              {"1": "GND", "2": "+3V3", "3": gpio[pin]})
        d.c(f"CA{pin}", "100p", f"DIV{pin}", "GND", 0, 0)

    # Pair bridges keep the lower conductor near ground so the dividers stay in range.
    pairs = [(1, 2), (3, 6), (4, 5), (7, 8)]
    diode_n = 3
    for a, b in pairs:
        for src, dst in ((a, f"BRH{a}{b}"), (b, f"BRH{a}{b}")):
            d.add(f"D{diode_n}", "Device", "D_Schottky", "B5819W", "Diode_SMD:D_SOD-123", 0, 0,
                  {"1": dst, "2": f"RJ{src}"})
            diode_n += 1
        # Bridge high node is only a bias. The measurement uses the pin dividers.
        d.r(f"RBR{a}", "1.00M", f"BRH{a}{b}", "GND", 0, 0)
        for src in (a, b):
            d.add(f"D{diode_n}", "Device", "D_Schottky", "B5819W", "Diode_SMD:D_SOD-123", 0, 0,
                  {"1": f"RJ{src}", "2": "GND"})
            diode_n += 1

    # Absolute-value front end. Divider ratio is 19.0, matching DIVIDER_RATIO.
    # U5 and U6 make the four pair magnitudes. U7 makes the two mode maxima.
    pair_nets = [("DIV1", "DIV2", "MAG12"), ("DIV3", "DIV6", "MAG36"),
                 ("DIV4", "DIV5", "MAG45"), ("DIV7", "DIV8", "MAG78")]
    # MCP6004 pin map: unit1 out1 in-2 in+3, unit2 out7 in-6 in+5,
    # unit3 out8 in-9 in+10, unit4 out14 in-13 in+12, power 4/11.
    amp_units = [
        (1, "1", "2", "3"),
        (2, "7", "6", "5"),
        (3, "8", "9", "10"),
        (4, "14", "13", "12"),
    ]
    diff_refs = ["U5", "U5", "U6", "U6"]
    # Each pair uses two difference amps. U5 units 1-4 cover pairs 1 and 2.
    # U6 units 1-4 cover pairs 3 and 4.
    rnum = 30
    for i, (va, vb, mag) in enumerate(pair_nets):
        ref = "U5" if i < 2 else "U6"
        unit_a = amp_units[(i % 2) * 2]
        unit_b = amp_units[(i % 2) * 2 + 1]
        out_a, inn_a, inp_a = unit_a[1], unit_a[2], unit_a[3]
        out_b, inn_b, inp_b = unit_b[1], unit_b[2], unit_b[3]
        # difference Va - Vb
        d.r(f"R{rnum}", "100k", va, f"DP{i}A", 0, 0); rnum += 1
        d.r(f"R{rnum}", "100k", f"DP{i}A", "GND", 0, 0); rnum += 1
        d.r(f"R{rnum}", "100k", vb, f"DN{i}A", 0, 0); rnum += 1
        d.r(f"R{rnum}", "100k", f"OUT{i}A", f"DN{i}A", 0, 0); rnum += 1
        # difference Vb - Va
        d.r(f"R{rnum}", "100k", vb, f"DP{i}B", 0, 0); rnum += 1
        d.r(f"R{rnum}", "100k", f"DP{i}B", "GND", 0, 0); rnum += 1
        d.r(f"R{rnum}", "100k", va, f"DN{i}B", 0, 0); rnum += 1
        d.r(f"R{rnum}", "100k", f"OUT{i}B", f"DN{i}B", 0, 0); rnum += 1
        pins = {"4": "+3V3", "11": "GND"}
        # The other pair on the same package is filled on the second loop pass.
        d.parts.append({"_pending_amp": (ref, unit_a[0], out_a, inn_a, inp_a, f"OUT{i}A", f"DN{i}A", f"DP{i}A")})
        d.parts.append({"_pending_amp": (ref, unit_b[0], out_b, inn_b, inp_b, f"OUT{i}B", f"DN{i}B", f"DP{i}B")})
        # ideal-diode max of the two half-waves
        d.parts.append({"_pending_max": (mag, f"OUT{i}A", f"OUT{i}B")})

    # Materialize op-amp units now that every unit net is known.
    amp_pins = {"U5": {"4": "+3V3", "11": "GND"}, "U6": {"4": "+3V3", "11": "GND"}, "U7": {"4": "+3V3", "11": "GND"}}
    amp_units_used = {"U5": set(), "U6": set(), "U7": set()}
    pending_max = []
    kept = []
    for part in d.parts:
        if "_pending_amp" in part:
            ref, unit, outp, inn, inp, out_net, inn_net, inp_net = part["_pending_amp"]
            amp_pins[ref][outp] = out_net
            amp_pins[ref][inn] = inn_net
            amp_pins[ref][inp] = inp_net
            amp_units_used[ref].add(unit)
        elif "_pending_max" in part:
            pending_max.append(part["_pending_max"])
        else:
            kept.append(part)
    d.parts = kept

    # U7 ideal diodes: unit 1/2 for mode A, unit 3/4 for mode B.
    max_map = [
        ("MAG12", "OUT0A", "OUT0B", "POE_A", 1, 2),
        ("MAG36", None, None, "POE_A", None, None),
        ("MAG45", "OUT2A", "OUT2B", "POE_B", 3, 4),
        ("MAG78", None, None, "POE_B", None, None),
    ]
    # Two ideal diodes per pair magnitude, then the mode node is the max of the two pair magnitudes.
    # Use a second max stage: pair magnitude already exists after the first max.
    diode_units = {
        "MAG12": (1, "1", "2", "3"),
        "MAG36": (2, "7", "6", "5"),
        "MAG45": (3, "8", "9", "10"),
        "MAG78": (4, "14", "13", "12"),
    }
    # First max: combine the two half-wave outputs into the pair magnitude.
    # That needs 8 ideal diodes, more than one quad. Do the pair max with Schottky
    # diodes instead, then buffer. Schottky drop is about 0.2 V, which scales to
    # about 4 V of PoE error. Use the op-amp ideal diode for the pair magnitude
    # and a second Schottky-free max for the mode by diode-ORing through
    # additional op-amps on U7 only for the two mode nodes, after pair magnitudes
    # are made with precision rectifiers built from the difference outputs.
    #
    # Pair magnitude is produced by a precision max of OUTA and OUTB.
    # Four pair magnitudes need eight ideal-diode amps. U7 has four. Add U10.
    amp_pins["U10"] = {"4": "+3V3", "11": "GND"}
    amp_units_used["U10"] = set()
    precision = [
        ("U7", 1, "1", "2", "3", "OUT0A", "MAG12"),
        ("U7", 2, "7", "6", "5", "OUT0B", "MAG12"),
        ("U7", 3, "8", "9", "10", "OUT1A", "MAG36"),
        ("U7", 4, "14", "13", "12", "OUT1B", "MAG36"),
        ("U10", 1, "1", "2", "3", "OUT2A", "MAG45"),
        ("U10", 2, "7", "6", "5", "OUT2B", "MAG45"),
        ("U10", 3, "8", "9", "10", "OUT3A", "MAG78"),
        ("U10", 4, "14", "13", "12", "OUT3B", "MAG78"),
    ]
    # Precision diode needs a series Schottky from amp output to the max node,
    # with feedback from the max node to the inverting input.
    dn = 40
    for ref, unit, outp, inn, inp, src, dst in precision:
        amp_pins[ref][outp] = f"{dst}_{src}_DRV"
        amp_pins[ref][inn] = dst
        amp_pins[ref][inp] = src
        amp_units_used[ref].add(unit)
        d.add(f"D{dn}", "Device", "D_Schottky", "BAT54", "Diode_SMD:D_SOD-123", 0, 0,
              {"1": dst, "2": f"{dst}_{src}_DRV"})
        dn += 1
    d.r("R90", "100k", "MAG12", "GND", 0, 0)
    d.r("R91", "100k", "MAG36", "GND", 0, 0)
    d.r("R92", "100k", "MAG45", "GND", 0, 0)
    d.r("R93", "100k", "MAG78", "GND", 0, 0)

    # Mode max uses two more ideal diodes. U11.
    amp_pins["U11"] = {"4": "+3V3", "11": "GND"}
    amp_units_used["U11"] = {1, 2, 3, 4}
    mode_precision = [
        (1, "1", "2", "3", "MAG12", "POE_A"),
        (2, "7", "6", "5", "MAG36", "POE_A"),
        (3, "8", "9", "10", "MAG45", "POE_B"),
        (4, "14", "13", "12", "MAG78", "POE_B"),
    ]
    for unit, outp, inn, inp, src, dst in mode_precision:
        amp_pins["U11"][outp] = f"{dst}_{src}_DRV"
        amp_pins["U11"][inn] = dst
        amp_pins["U11"][inp] = src
        d.add(f"D{dn}", "Device", "D_Schottky", "BAT54", "Diode_SMD:D_SOD-123", 0, 0,
              {"1": dst, "2": f"{dst}_{src}_DRV"})
        dn += 1
    d.r("R94", "100k", "POE_A", "GND", 0, 0)
    d.r("R95", "100k", "POE_B", "GND", 0, 0)
    d.r("R96", "1k", "POE_A", "POE_A_ADC", 0, 0)
    d.r("R97", "1k", "POE_B", "POE_B_ADC", 0, 0)
    d.c("C20", "100n", "POE_A_ADC", "GND", 0, 0)
    d.c("C21", "100n", "POE_B_ADC", "GND", 0, 0)
    d.add("DC9", "Diode", "BAT54S", "BAT54S", "Package_TO_SOT_SMD:SOT-23", 0, 0,
          {"1": "GND", "2": "+3V3", "3": "POE_A_ADC"})
    d.add("DC10", "Diode", "BAT54S", "BAT54S", "Package_TO_SOT_SMD:SOT-23", 0, 0,
          {"1": "GND", "2": "+3V3", "3": "POE_B_ADC"})

    for ref in ("U5", "U6", "U7", "U10", "U11"):
        d.add(ref, "Amplifier_Operational", "MCP6004", "MCP6004",
              "Package_SO:SOIC-14_3.9x8.7mm_P1.27mm", 0, 0, amp_pins[ref])
        d.c(f"C{ref}", "100n", "+3V3", "GND", 0, 0)

    # Hardware PoE cutoff. Both comparators share one open-collector enable.
    d.add("U8", "Comparator", "LM393", "LM393", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm", 0, 0, {
        "1": "POE_CLEAR", "2": "POE_A", "3": "VTH",
        "7": "POE_CLEAR", "6": "POE_B", "5": "VTH",
        "8": "+3V3", "4": "GND",
    })
    d.c("CU8", "100n", "+3V3", "GND", 0, 0)
    d.r("R98", "61.9k", "+3V3", "VTH", 0, 0)
    d.r("R99", "10.0k", "VTH", "GND", 0, 0)
    d.r("R100", "10k", "POE_CLEAR", "+3V3", 0, 0)
    d.r("R101", "100k", "POE_CLEAR", "GND", 0, 0)
    d.r("R102", "1.00M", "POE_CLEAR", "VTH", 0, 0)
    d.add("Q6", "Transistor_BJT", "MMBT3904", "MMBT3904", "Package_TO_SOT_SMD:SOT-23", 0, 0,
          {"1": "LED_BASE", "2": "GND", "3": "LED_K"})
    d.r("R103", "4.7k", "POE_CLEAR", "LED_BASE", 0, 0)

    for i, (x, y) in enumerate([(4, 4), (BOARD_W - 4, 4), (4, BOARD_H - 4), (BOARD_W - 4, BOARD_H - 4)], start=1):
        d.add(f"H{i}", "Mechanical", "MountingHole", "M2", "MountingHole:MountingHole_2.2mm_M2", 0, 0, {})

    assign_schematic_positions(d)
    return d


def assign_schematic_positions(d: Design) -> None:
    """Place symbols on a readable grid, grouped by function."""
    groups = [
        ("Power", ["J2", "F1", "R1", "R2", "D1", "J3", "U3", "R3", "R4", "R5", "R6", "LED1", "R7",
                   "C1", "C2", "C3", "Q1", "R8", "D2", "Q2", "R9", "R10", "Q3", "R11", "R12",
                   "U4", "C4", "C5", "C6", "R13", "LED2"]),
        ("MCU", ["U1", "C7", "C8", "R14", "C9", "R15", "SW3", "SW4", "U2", "C10", "Q4", "Q5",
                 "R16", "R17", "SW1", "SW2", "J4", "R18", "R19", "J5"]),
        ("Jack", ["J1"] + [f"TVS{i}" for i in range(1, 9)] + [f"RD{i}" for i in range(1, 9)]
                 + [f"RB{i}" for i in range(1, 9)] + [f"CA{i}" for i in range(1, 9)]),
        ("Isolate", [f"K{i}" for i in range(1, 9)] + [f"RL{i}" for i in range(1, 9)]
                   + [f"RS{i}" for i in range(1, 9)] + [f"DC{i}" for i in range(1, 9)]
                   + ["Q6", "R103", "U8", "CU8", "R98", "R99", "R100", "R101", "R102"]),
        ("Analog", ["U5", "U6", "U7", "U10", "U11", "CU5", "CU6", "CU7", "CU10", "CU11",
                    "R90", "R91", "R92", "R93", "R94", "R95", "R96", "R97", "C20", "C21", "DC9", "DC10"]
                   + [p["ref"] for p in d.parts if p["ref"].startswith("D") and p["ref"][1:].isdigit()]
                   + [p["ref"] for p in d.parts if p["ref"].startswith("R") and p["ref"][1:].isdigit()
                      and 30 <= int(p["ref"][1:]) <= 89]
                   + [p["ref"] for p in d.parts if p["ref"].startswith("RBR")]),
        ("Mech", ["H1", "H2", "H3", "H4"]),
    ]
    by_ref = {p["ref"]: p for p in d.parts}
    placed = set()
    y = 30.48
    for _name, refs in groups:
        x = 30.48
        row_h = 45.72
        for ref in refs:
            part = by_ref.get(ref)
            if part is None or ref in placed:
                continue
            part["x"] = x
            part["y"] = y
            placed.add(ref)
            x += 55.88
            if x > 760:
                x = 30.48
                y += row_h
        y += row_h + 10.16
    for part in d.parts:
        if part["ref"] not in placed:
            part["x"] = 25.4
            part["y"] = y
            y += 25.4


def units_for(d: Design, part: dict) -> list[int]:
    if part["lib"] == "cable_tester":
        return [1]
    units = sorted({p["unit"] for p in d.db.get(part["lib"], part["name"])["pins"] if p["unit"] > 0})
    return units or [1]


def _is_power_pin(d: Design, part: dict, number: str) -> bool:
    pins = d.db.get(part["lib"], part["name"])["pins"]
    units = {p["unit"] for p in pins if p["number"] == number}
    return units == {0} or (len(units) == 1 and part["unit"] != max(units_for(d, part)) and number in part["pins"] and part["pins"][number] in ("+3V3", "GND", "VSYS"))


def pin_sheet_pos(part: dict, pin: dict) -> tuple[float, float, int]:
    # Library +Y maps to schematic -Y. Outward direction is opposite the pin angle.
    sx = part["x"] + pin["x"]
    sy = part["y"] - pin["y"]
    outward = (pin["angle"] + 180) % 360
    return sx, sy, outward


def write_schematic(d: Design) -> None:
    embedded = []
    seen = set()
    embedded.append(AQY_SYMBOL.replace('(symbol "AQY210S"', '(symbol "cable_tester:AQY210S"', 1))
    for part in d.parts:
        key = (part["lib"], part["name"])
        if key in seen or part["lib"] == "cable_tester":
            continue
        seen.add(key)
        embedded.extend(d.db.embedded(part["lib"], part["name"]))

    body = []
    instances = []
    for part in d.parts:
        if part["lib"] == "Mechanical":
            continue
        if part["lib"] == "cable_tester":
            units = [1]
        else:
            units = sorted({p["unit"] for p in d.db.get(part["lib"], part["name"])["pins"] if p["unit"] > 0})
            if not units:
                units = [1]
        for unit_index, unit in enumerate(units):
            clone = dict(part)
            clone["unit"] = unit
            clone["x"] = part["x"] + unit_index * 35.56
            instances.append(clone)

    for part in instances:
        if part["lib"] == "cable_tester":
            pins = _custom_pins()
        else:
            pins = [p for p in d.db.get(part["lib"], part["name"])["pins"] if p["unit"] in (0, part["unit"])]
        lib_id = "cable_tester:AQY210S" if part["lib"] == "cable_tester" else f'{part["lib"]}:{part["name"]}'
        pin_lines = "\n".join(f'    (pin "{p["number"]}" (uuid {uid()}))' for p in pins) if pins else ""
        if part["lib"] == "cable_tester":
            pin_lines = "\n".join(f'    (pin "{n}" (uuid {uid()}))' for n in ("1", "2", "3", "4"))
        wire_pins = pins
        if part["unit"] != units_for(d, part)[0]:
            wire_pins = [p for p in pins if p["unit"] != 0]
        body.append(
            f'''  (symbol (lib_id "{lib_id}") (at {part["x"]:.2f} {part["y"]:.2f} {part["rot"]}) (unit {part["unit"]})
    (in_bom yes) (on_board yes) (dnp no)
    (uuid {uid()})
    (property "Reference" "{part["ref"]}" (at {part["x"]+2.54:.2f} {part["y"]-5.08:.2f} 0) (effects (font (size 1.27 1.27)) (justify left)))
    (property "Value" "{part["value"]}" (at {part["x"]+2.54:.2f} {part["y"]-2.54:.2f} 0) (effects (font (size 1.27 1.27)) (justify left)))
    (property "Footprint" "{part["footprint"]}" (at {part["x"]:.2f} {part["y"]:.2f} 0) (effects (font (size 1.27 1.27)) hide))
    (property "Datasheet" "" (at {part["x"]:.2f} {part["y"]:.2f} 0) (effects (font (size 1.27 1.27)) hide))
{pin_lines}
    (instances (project "cable-tester" (path "/" (reference "{part["ref"]}") (unit {part["unit"]}))))
  )'''
        )
        for pin in wire_pins:
            net = part["pins"].get(pin["number"])
            sx, sy, outward = pin_sheet_pos(part, pin)
            dx = 2.54 if outward == 0 else -2.54 if outward == 180 else 0
            dy = 2.54 if outward == 270 else -2.54 if outward == 90 else 0
            # Library angle 0 points toward +X in library space, which is still +X on the sheet.
            # Outward is therefore opposite that direction.
            if outward == 0:
                dx, dy = 2.54, 0
            elif outward == 180:
                dx, dy = -2.54, 0
            elif outward == 90:
                dx, dy = 0, -2.54
            else:
                dx, dy = 0, 2.54
            ex, ey = sx + dx, sy + dy
            if net is None:
                body.append(f'  (no_connect (at {sx:.2f} {sy:.2f}) (uuid {uid()}))')
                continue
            body.append(
                f'  (wire (pts (xy {sx:.2f} {sy:.2f}) (xy {ex:.2f} {ey:.2f})) (stroke (width 0) (type default)) (uuid {uid()}))'
            )
            justify = "left" if dx >= 0 else "right"
            body.append(
                f'  (label "{net}" (at {ex:.2f} {ey:.2f} {outward}) (effects (font (size 1.27 1.27)) (justify {justify} bottom)) (uuid {uid()}))'
            )

    # Mounting holes have no symbol in the stock Mechanical library on every install.
    # They are board-only items and are omitted from the schematic.

    text = f'''(kicad_sch (version 20221206) (generator eeschema)
  (uuid {uid()})
  (paper "A0")
  (title_block
    (title "ESP32 Ethernet and PoE cable tester")
    (date "2026-12-17")
    (rev "A")
    (company "Cable-Tester")
    (comment 1 "Matches firmware pin map in include/pins.h")
    (comment 2 "PoE divider ratio 19.0, lockout threshold set below 12 V")
  )
  (lib_symbols
{chr(10).join(embedded)}
  )
{chr(10).join(body)}
  (sheet_instances (path "/" (page "1")))
)
'''
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "cable-tester.kicad_sch").write_text(text)


def _custom_pins() -> list[dict]:
    return [
        {"unit": 1, "number": "1", "x": -7.62, "y": 2.54, "angle": 0},
        {"unit": 1, "number": "2", "x": -7.62, "y": -2.54, "angle": 0},
        {"unit": 1, "number": "3", "x": 7.62, "y": -2.54, "angle": 180},
        {"unit": 1, "number": "4", "x": 7.62, "y": 2.54, "angle": 180},
    ]


SymbolDB.db_pins_custom = lambda self: _custom_pins()


def main() -> None:
    design = build()
    write_schematic(design)
    print(f"parts {len(design.parts)} nets {len(set(design.nets.values()))}")
    (OUT / "intended_nets.json").write_text(json.dumps(design.nets, indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
