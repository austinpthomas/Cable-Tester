#!/usr/bin/env python3
"""Place, route, and check the cable-tester PCB."""

from __future__ import annotations

import json
import math
import subprocess
from pathlib import Path

import pcbnew

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "cable-tester"
FP = Path("/usr/share/kicad/footprints")
BOARD_W = 180.0
BOARD_H = 146.0

# Antenna keepout from the ESP32-WROOM-32 courtyard, in footprint coordinates.
ANT_KEEPOUT = (-24.0, -30.74, 24.0, -9.8)


def mm(value: float) -> int:
    return pcbnew.FromMM(value)


def load_fp(footprint: str) -> pcbnew.FOOTPRINT:
    lib, name = footprint.split(":", 1)
    fp = pcbnew.FootprintLoad(str(FP / f"{lib}.pretty"), name)
    if fp is None:
        raise RuntimeError(footprint)
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    return fp


def net_of(board: pcbnew.BOARD, name: str) -> pcbnew.NETINFO_ITEM:
    existing = board.FindNet(name)
    if existing:
        return existing
    item = pcbnew.NETINFO_ITEM(board, name)
    board.Add(item)
    return item


def add_outline(board: pcbnew.BOARD) -> None:
    corners = [(0, 0), (BOARD_W, 0), (BOARD_W, BOARD_H), (0, BOARD_H), (0, 0)]
    for (x1, y1), (x2, y2) in zip(corners, corners[1:]):
        seg = pcbnew.PCB_SHAPE(board)
        seg.SetShape(pcbnew.SHAPE_T_SEGMENT)
        seg.SetLayer(pcbnew.Edge_Cuts)
        seg.SetStart(pcbnew.VECTOR2I(mm(x1), mm(y1)))
        seg.SetEnd(pcbnew.VECTOR2I(mm(x2), mm(y2)))
        seg.SetWidth(mm(0.1))
        board.Add(seg)


def place(board, ref, footprint, value, x, y, rot=0):
    fp = load_fp(footprint)
    fp.SetReference(ref)
    fp.SetValue(value)
    fp.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
    fp.SetOrientationDegrees(rot)
    board.Add(fp)
    return fp


def placement() -> dict[str, tuple]:
    """Reference -> (x, y, rotation)."""
    pos = {
        "J1": (16.0, 52.0, 180),
        "SW2": (34.0, 74.0, 0),
        "U1": (124.0, 36.0, 0),
        "J2": (160.0, 68.0, 90),
        "U2": (142.0, 68.0, 0),
        "J4": (48.0, 12.0, 0),
        "SW1": (66.0, 14.0, 0),
        "J5": (78.0, 12.0, 0),
        "SW3": (150.0, 50.0, 0),
        "SW4": (158.0, 50.0, 0),
        "J3": (18.0, 88.0, 0),
        "U3": (36.0, 86.0, 0),
        "U4": (52.0, 86.0, 0),
        "Q1": (64.0, 86.0, 0),
        "Q2": (72.0, 86.0, 0),
        "Q3": (80.0, 86.0, 0),
        "Q4": (142.0, 82.0, 0),
        "Q5": (150.0, 82.0, 0),
        "Q6": (88.0, 62.0, 0),
        "U8": (78.0, 62.0, 0),
        "LED1": (44.0, 94.0, 0),
        "LED2": (56.0, 94.0, 0),
        "F1": (150.0, 58.0, 0),
        "D1": (150.0, 74.0, 0),
        "H1": (4.0, 4.0, 0),
        "H2": (176.0, 4.0, 0),
        "H3": (4.0, 142.0, 0),
        "H4": (176.0, 142.0, 0),
    }
    # Continuity switches and series parts sit between the jack and the MCU.
    for i in range(8):
        y = 28.0 + i * 5.2
        pos[f"K{i+1}"] = (42.0, y, 0)
        pos[f"RL{i+1}"] = (50.0, y, 0)
        pos[f"RS{i+1}"] = (58.0, y, 0)
        pos[f"DC{i+1}"] = (66.0, y, 0)
        pos[f"TVS{i+1}"] = (28.0, 22.0 + i * 8.0, 90)
        pos[f"RD{i+1}"] = (28.0, 68.0 + (i % 4) * 0, 0)
    # Dividers in two rows under the jack area, clear of the antenna keepout.
    for i in range(8):
        pos[f"RD{i+1}"] = (8.0 + (i % 4) * 9.0, 96.0 + (i // 4) * 6.0, 0)
        pos[f"RB{i+1}"] = (8.0 + (i % 4) * 9.0, 108.0 + (i // 4) * 5.0, 90)
        pos[f"CA{i+1}"] = (46.0 + (i % 4) * 6.0, 96.0 + (i // 4) * 5.0, 0)
    # Analog section, left of the ESP32 and below the antenna keepout.
    pos.update({
        "U5": (78.0, 78.0, 0),
        "U6": (92.0, 78.0, 0),
        "U7": (106.0, 78.0, 0),
        "U10": (120.0, 92.0, 0),
        "U11": (136.0, 92.0, 0),
        "DC9": (150.0, 92.0, 0),
        "DC10": (158.0, 92.0, 0),
    })
    return pos


def auto_place_rest(parts: dict, placed: dict) -> None:
    """Put remaining passives in the lower-right service area."""
    x, y = 8.0, 122.0
    for ref in sorted(parts):
        if ref in placed:
            continue
        placed[ref] = (x, y, 0)
        x += 6.4
        if x > 172.0:
            x = 8.0
            y += 4.6
        if y > 143.0:
            raise RuntimeError(f"placement overflow at {ref}")


def courtyard_boxes(board):
    boxes = []
    for fp in board.GetFootprints():
        box = fp.GetBoundingBox(False, False)
        boxes.append((fp.GetReference(), box))
    return boxes


def report_overlaps(board) -> list[str]:
    boxes = courtyard_boxes(board)
    hits = []
    for i, (ra, ba) in enumerate(boxes):
        for rb, bb in boxes[i + 1 :]:
            if ba.Intersects(bb):
                hits.append(f"{ra} overlaps {rb}")
    return hits


class Router:
    def __init__(self, board, keepout):
        self.board = board
        self.step = 0.25
        self.nx = int(BOARD_W / self.step) + 1
        self.ny = int(BOARD_H / self.step) + 1
        self.blocked = [bytearray(self.nx * self.ny) for _ in range(2)]
        self.pad_block = [bytearray(self.nx * self.ny) for _ in range(2)]
        self.pad_net = [[""] * (self.nx * self.ny) for _ in range(2)]
        self.keepout = keepout
        self.active_net = ""
        self._mark_keepout()
        self._mark_pads(inflate=0.30)

    def idx(self, ix, iy):
        return iy * self.nx + ix

    def cell(self, x, y):
        return int(round(x / self.step)), int(round(y / self.step))

    def xy(self, ix, iy):
        return ix * self.step, iy * self.step

    def _mark_keepout(self):
        x1, y1, x2, y2 = self.keepout
        x1 -= 1.0
        y1 -= 1.0
        x2 += 1.0
        y2 += 1.0
        for iy in range(self.ny):
            for ix in range(self.nx):
                x, y = self.xy(ix, iy)
                if x1 <= x <= x2 and y1 <= y <= y2:
                    self.blocked[0][self.idx(ix, iy)] = 1
                    self.blocked[1][self.idx(ix, iy)] = 1
        # keepout uses the permanent blocked map

    def _mark_rect(self, layer, x1, y1, x2, y2, net_name=""):
        ix1 = max(0, int(math.floor(x1 / self.step)))
        iy1 = max(0, int(math.floor(y1 / self.step)))
        ix2 = min(self.nx - 1, int(math.ceil(x2 / self.step)))
        iy2 = min(self.ny - 1, int(math.ceil(y2 / self.step)))
        for iy in range(iy1, iy2 + 1):
            row = iy * self.nx
            for ix in range(ix1, ix2 + 1):
                self.pad_block[layer][row + ix] = 1
                if net_name:
                    self.pad_net[layer][row + ix] = net_name

    def is_blocked(self, layer, ix, iy):
        index = self.idx(ix, iy)
        if self.blocked[layer][index]:
            return True
        if self.pad_block[layer][index] and self.pad_net[layer][index] != self.active_net:
            return True
        return False

    def _mark_pads(self, inflate):
        for fp in self.board.GetFootprints():
            for pad in fp.Pads():
                box = pad.GetBoundingBox()
                x1 = pcbnew.ToMM(box.GetX()) - inflate
                y1 = pcbnew.ToMM(box.GetY()) - inflate
                x2 = pcbnew.ToMM(box.GetRight()) + inflate
                y2 = pcbnew.ToMM(box.GetBottom()) + inflate
                layers = []
                if pad.IsOnLayer(pcbnew.F_Cu):
                    layers.append(0)
                if pad.IsOnLayer(pcbnew.B_Cu):
                    layers.append(1)
                if pad.GetAttribute() == pcbnew.PAD_ATTRIB_PTH:
                    layers = [0, 1]
                cells = []
                ix1 = max(0, int(math.floor(x1 / self.step)))
                iy1 = max(0, int(math.floor(y1 / self.step)))
                ix2 = min(self.nx - 1, int(math.ceil(x2 / self.step)))
                iy2 = min(self.ny - 1, int(math.ceil(y2 / self.step)))
                for iy in range(iy1, iy2 + 1):
                    for ix in range(ix1, ix2 + 1):
                        cells.append((ix, iy))
                for layer in layers:
                    self._mark_rect(layer, x1, y1, x2, y2, pad.GetNetname() or "")

    def free_near(self, x, y, layer):
        ix, iy = self.cell(x, y)
        best = None
        for radius in range(0, 16):
            for dy in range(-radius, radius + 1):
                for dx in range(-radius, radius + 1):
                    if max(abs(dx), abs(dy)) != radius:
                        continue
                    nx, ny = ix + dx, iy + dy
                    margin = 4
                if margin <= nx < self.nx - margin and margin <= ny < self.ny - margin:
                        if not self.is_blocked(layer, nx, ny):
                            return nx, ny
            if best:
                return best
        return None

    def open_net(self, name):
        opened = []
        for layer, ix, iy in self.pad_cells.get(name, []):
            index = self.idx(ix, iy)
            if self.blocked[layer][index]:
                self.blocked[layer][index] = 0
                opened.append((layer, index))
        return opened

    def close_cells(self, opened):
        for layer, index in opened:
            self.blocked[layer][index] = 1

    def route(self, start, goal):
        """A* from start cell/layer to goal cell/layer. Returns list of (ix, iy, layer)."""
        import heapq

        sx, sy, sl = start
        gx, gy, gl = goal
        start_key = (sx, sy, sl)
        goal_key = (gx, gy, gl)
        heap = [(0, start_key)]
        came = {start_key: None}
        cost = {start_key: 0}
        steps = ((1, 0), (-1, 0), (0, 1), (0, -1))
        while heap:
            _, current = heapq.heappop(heap)
            if current == goal_key:
                path = []
                while current is not None:
                    path.append(current)
                    current = came[current]
                path.reverse()
                return path
            cx, cy, cl = current
            neighbors = [(cx + dx, cy + dy, cl) for dx, dy in steps]
            neighbors.append((cx, cy, 1 - cl))
            for nx, ny, nl in neighbors:
                margin = 4
                if not (margin <= nx < self.nx - margin and margin <= ny < self.ny - margin):
                    continue
                if self.is_blocked(nl, nx, ny) and (nx, ny, nl) != goal_key:
                    continue
                step_cost = 8 if nl != cl else 1
                new_cost = cost[current] + step_cost
                key = (nx, ny, nl)
                if new_cost < cost.get(key, 1e18):
                    cost[key] = new_cost
                    priority = new_cost + abs(nx - gx) + abs(ny - gy) + (0 if nl == gl else 4)
                    came[key] = current
                    heapq.heappush(heap, (priority, key))
        return None

    def occupy_path(self, path, inflate_cells=2):
        for index, (ix, iy, layer) in enumerate(path):
            via = False
            if index and path[index - 1][2] != layer:
                via = True
            if index + 1 < len(path) and path[index + 1][2] != layer:
                via = True
            layers = (0, 1) if via else (layer,)
            radius = 3 if via else inflate_cells
            for mark in layers:
                for dy in range(-radius, radius + 1):
                    for dx in range(-radius, radius + 1):
                        nx, ny = ix + dx, iy + dy
                        if 0 <= nx < self.nx and 0 <= ny < self.ny:
                            self.blocked[mark][self.idx(nx, ny)] = 1


def add_track(board, x1, y1, x2, y2, layer, net, width):
    track = pcbnew.PCB_TRACK(board)
    track.SetStart(pcbnew.VECTOR2I(mm(x1), mm(y1)))
    track.SetEnd(pcbnew.VECTOR2I(mm(x2), mm(y2)))
    track.SetLayer(pcbnew.F_Cu if layer == 0 else pcbnew.B_Cu)
    track.SetWidth(mm(width))
    track.SetNet(net)
    board.Add(track)


def add_via(board, x, y, net):
    via = pcbnew.PCB_VIA(board)
    via.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
    via.SetWidth(mm(0.6))
    via.SetDrill(mm(0.3))
    via.SetNet(net)
    via.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
    board.Add(via)


def pad_point(pad):
    pos = pad.GetPosition()
    return pcbnew.ToMM(pos.x), pcbnew.ToMM(pos.y)


def route_board(board, nets) -> list[str]:
    esp = next(fp for fp in board.GetFootprints() if fp.GetReference() == "U1")
    ex, ey = pcbnew.ToMM(esp.GetPosition().x), pcbnew.ToMM(esp.GetPosition().y)
    keep = (ex + ANT_KEEPOUT[0], ey + ANT_KEEPOUT[1], ex + ANT_KEEPOUT[2], ey + ANT_KEEPOUT[3])
    router = Router(board, keep)
    pads_by_net = {}
    for fp in board.GetFootprints():
        for pad in fp.Pads():
            name = pad.GetNetname()
            if not name or name == "GND":
                continue
            pads_by_net.setdefault(name, []).append(pad)

    failed = []
    # Short nets first.
    priority = (
        "RJ", "GPIO", "U0", "USB", "POE", "DIV", "BTN", "EN", "VBUS", "VBAT",
        "VSYS", "VREG",         "+3V3", "VSYS", "VBAT", "VREG", "VBUS", "LED_K", "DTR", "RTS", "EN",
    )

    def rank(name):
        for index, prefix in enumerate(priority):
            if name.startswith(prefix) or name == prefix:
                return (0, index, len(pads_by_net[name]), name)
        return (1, len(pads_by_net[name]), name)

    order = sorted(pads_by_net, key=rank)
    for name in order:
        pads = pads_by_net[name]
        if len(pads) < 2:
            continue
        net = board.FindNet(name)
        width = 0.4 if name in {"VBUS", "VBUS_F", "VBAT", "VSYS", "VREG_IN", "+3V3"} else 0.2
        router.active_net = name
        anchors = []
        for pad in pads:
            x, y = pad_point(pad)
            layer = 0 if pad.IsOnLayer(pcbnew.F_Cu) or pad.GetAttribute() == pcbnew.PAD_ATTRIB_PTH else 1
            cell = router.free_near(x, y, layer)
            if cell is None or abs(cell[0] * router.step - x) > 2.0 or abs(cell[1] * router.step - y) > 2.0:
                failed.append(name)
                anchors = []
                break
            anchors.append((cell[0], cell[1], layer, x, y))
        if not anchors:
            continue
        if not anchors:
            continue
        connected = [anchors[0]]
        remaining = anchors[1:]
        ok = True
        net_paths = []
        while remaining:
            best = None
            for i, cand in enumerate(remaining):
                for src in connected:
                    dist = abs(cand[0] - src[0]) + abs(cand[1] - src[1])
                    if best is None or dist < best[0]:
                        best = (dist, i, src, cand)
            _, index, src, cand = best
            path = router.route((src[0], src[1], src[2]), (cand[0], cand[1], cand[2]))
            if path is None:
                failed.append(name)
                ok = False
                break
            # Stub from pad center to the free cell, then the maze path.
            add_track(board, src[3], src[4], *router.xy(src[0], src[1]), src[2], net, width)
            add_track(board, cand[3], cand[4], *router.xy(cand[0], cand[1]), cand[2], net, width)
            prev = path[0]
            for point in path[1:]:
                if point[2] != prev[2]:
                    add_via(board, *router.xy(prev[0], prev[1]), net)
                else:
                    x1, y1 = router.xy(prev[0], prev[1])
                    x2, y2 = router.xy(point[0], point[1])
                    add_track(board, x1, y1, x2, y2, prev[2], net, width)
                prev = point
            net_paths.append(path)
            connected.append(cand)
            remaining.pop(index)
        for path in net_paths:
            router.occupy_path(path)
        if not ok:
            continue
    return failed


def add_zones(board) -> None:
    gnd = board.FindNet("GND")
    for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
        zone = pcbnew.ZONE(board)
        zone.SetLayer(layer)
        zone.SetNet(gnd)
        zone.SetLocalClearance(mm(0.25))
        zone.SetMinThickness(mm(0.2))
        zone.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
        outline = zone.Outline()
        outline.NewOutline()
        for x, y in ((0.4, 0.4), (BOARD_W - 0.4, 0.4), (BOARD_W - 0.4, BOARD_H - 0.4), (0.4, BOARD_H - 0.4)):
            outline.Append(mm(x), mm(y))
        board.Add(zone)
    filler = pcbnew.ZONE_FILLER(board)
    filler.Fill(board.Zones())


def add_text(board, text, x, y, size=1.2):
    item = pcbnew.PCB_TEXT(board)
    item.SetText(text)
    item.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
    item.SetLayer(pcbnew.F_SilkS)
    item.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
    item.SetTextThickness(mm(0.15))
    board.Add(item)


def build() -> None:
    design_parts = {}
    # Footprints and values come from the schematic netlist companion file.
    sch = (OUT / "cable-tester.kicad_sch").read_text()
    # Use intended nets plus the design script's part table via the generated JSON of refs.
    import importlib.util
    spec = importlib.util.spec_from_file_location("design", Path(__file__).with_name("build_design.py"))
    design = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(design)
    model = design.build()
    nets = json.loads((OUT / "intended_nets.json").read_text())

    board = pcbnew.BOARD()
    board.SetCopperLayerCount(2)
    settings = board.GetDesignSettings()
    settings.m_TrackMinWidth = mm(0.15)
    settings.m_MinClearance = mm(0.15)
    settings.m_ViasMinSize = mm(0.5)
    settings.m_MinThroughDrill = mm(0.2)
    add_outline(board)

    placed = placement()
    parts = {p["ref"]: p for p in model.parts}
    auto_place_rest(parts, placed)

    for ref, part in parts.items():
        x, y, rot = placed[ref]
        fp = place(board, ref, part["footprint"], part["value"], x, y, rot)
        for pad in fp.Pads():
            key = f"{ref}.{pad.GetNumber()}"
            net_name = nets.get(key)
            if net_name:
                pad.SetNet(net_of(board, net_name))

    overlaps = report_overlaps(board)
    print("overlaps", len(overlaps), flush=True)
    for hit in overlaps[:60]:
        print(" ", hit, flush=True)

    failed = route_board(board, nets)
    print("unrouted", failed, flush=True)
    pcbnew.SaveBoard(str(OUT / "cable-tester.kicad_pcb"), board)
    print("saved", flush=True)
    add_text(board, "CABLE TESTER", 48, 22, 1.6)
    add_text(board, "RJ45 1-8", 6, 40, 1.0)
    add_text(board, "OLED GND 3V3 SCL SDA", 40, 8, 1.0)
    add_text(board, "ANTENNA KEEPOUT", 112, 6, 1.0)
    add_text(board, "USB-C", 150, 62, 1.0)
    add_text(board, "1S LIPO", 8, 84, 1.0)

    pcbnew.SaveBoard(str(OUT / "cable-tester.kicad_pcb"), board)
    report = OUT / "drc.rpt"
    pcbnew.WriteDRCReport(board, str(report), pcbnew.EDA_UNITS_MILLIMETRES, True)
    print(report.read_text()[:2500])


if __name__ == "__main__":
    build()
