#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""make_skin.py - draws Anvil's touch UI for the MPC into skins/ (and preview/*.png to look at).

    python3 tools/make_skin.py          (after a native build: reads build/params.json)

The look: a semi-modular percussion synthesizer's top panel. A magenta enclosure between wooden cheeks; the
patch bay on it (pink labels for the inputs, black ones for the outputs, black nuts with a silver ring); a black
panel below with grey-blue section bars and white legends; smooth black knobs with a light line and a ring of
ticks (the FREQUENCY and TEMPO knobs with a white scale arc); small chrome toggles in round bezels; red step
lights; three red rubber keys. The maker's name and logo are not there: the name is ANVIL, in outlined letters of
its own, and an anvil is the emblem.

Pages (function keys):
  F1 PANEL         the whole top face, every control where it is; the patch bay shows the six cables' plugs
  F2 SEQUENCER     the sequencer, larger: TEMPO, CLOCK, SCALE, the keys, the PITCH and VEL rows
  F3 PATCH 1-3, PATCH 4-6 (F3 again): the cables, each a source, a destination and an amount
  F4 SETUP         how notes play, the PITCH knobs' range, quantize, length, VCO reset, the clock, the program
Q-Links: on PANEL the VCO 1 row, the VCO 2 row, the filter, the noise and output; on SEQUENCER pitch 1-4, 5-8,
velocity 1-4, 5-8; elsewhere each row (or block) of four.

The layout is written in the coordinates of the 2000 x 1149 top view the panel follows; PANEL maps them with one
scale, the other pages place their controls themselves. Needs Pillow. The JSON writer follows Felis's and
Terrarium's tools/make_skin.py (same author); the format: docs/ui-reference.md of the MPC Plugin SDK.
"""

import json
import math
import os
import random

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "skins")
PREVIEW = os.path.join(ROOT, "preview")
SS = 2                       # supersampling of the page pictures
W, H = 1280, 628
KNOB_FRAMES = 127

# colours (measured on the photograph)
PINK = (203, 51, 172)
PINK_LT = (214, 92, 190)
PANEL = (30, 30, 30)
BAR = (100, 104, 120)
BAR_LT = (116, 121, 138)
SILK = (238, 238, 236)
OUTBOX = (40, 40, 41)
RED_ON = (254, 42, 42)
LED_OFF = (82, 82, 80)
AMBER = (255, 226, 50)
WOOD = (66, 42, 32)
FOCUS = (255, 255, 255)
CABLES = [(244, 204, 40), (40, 196, 236), (250, 132, 40), (96, 210, 96), (240, 240, 240), (160, 116, 240)]

# ------------------------------------------------------------------------------------------------ the panel
# photo coordinates. K: knob (size: "std" or "big"), SW: a toggle (positions top to bottom; the parameter's choices
# count from the bottom), SC: the SCALE switch
ROW1, ROW2, PITCH_Y, LED_Y, VEL_Y = 395, 568, 733, 822, 908
STEP_X = [710 + 158.57 * i for i in range(8)]

CONTROLS = [
    ("K", "VCO1 Frequency", 178, ROW1, "big"), ("SW", "VCO1 Shape", 318, ROW1, 2), ("K", "VCO1 Envelope", 455, ROW1, "bi"),
    ("SW", "Seq Pitch Mod", 595, ROW1, 3), ("K", "VCO1 Level", 733, ROW1, "std"), ("K", "VCO EG Decay", 908, ROW1, "std"),
    ("SW", "Noise Color", 1067, ROW1, 2), ("K", "Noise/Ext", 1185, ROW1, "std"),
    ("SW", "VCA Mode", 1543, ROW1, 2), ("K", "VCA Decay", 1662, ROW1, "std"), ("K", "Volume", 1820, ROW1, "std"),
    ("K", "VCO2 Frequency", 178, ROW2, "big"), ("SW", "VCO2 Shape", 318, ROW2, 2), ("K", "VCO2 Envelope", 455, ROW2, "bi"),
    ("SW", "Hard Sync", 595, ROW2, 2), ("K", "VCO2 Level", 733, ROW2, "std"), ("K", "1-2 FM Amt", 908, ROW2, "std"),
    ("SW", "VCF Mode", 1067, ROW2, 2), ("K", "Cutoff", 1185, ROW2, "std"), ("K", "Resonance", 1345, ROW2, "std"),
    ("K", "VCF Decay", 1503, ROW2, "std"), ("K", "VCF Envelope", 1662, ROW2, "bi"), ("K", "Noise/VCF Mod", 1820, ROW2, "std"),
    ("K", "Tempo", 178, 762, "big"), ("SW", "Clock", 318, 762, 3), ("SC", "Scale", 456, 762, None),
] + [("K", "Pitch %d" % (i + 1), STEP_X[i], PITCH_Y, "bi") for i in range(8)] \
  + [("K", "Vel %d" % (i + 1), STEP_X[i], VEL_Y, "std") for i in range(8)]

L, S = 25, 17               # legend sizes (photo px): a control's name, its positions
LEGENDS = [
    (178, 325, "FREQUENCY", L), (318, 340, "SHAPE", L), (318, 361, "~square", S), (318, 432, "~tri", S),
    (455, 325, "ENVELOPE", L), (418, 448, "–", S), (494, 448, "+", S),
    (595, 340, "SEQ PITCH MOD", L), (595, 361, "OSC 1 & 2", S), (640, 395, "OFF", S), (595, 431, "OSC 2", S),
    (733, 325, "LEVEL", L), (908, 325, "DECAY", L),
    (1067, 340, "COLOR", L), (1067, 361, "PINK", S), (1067, 431, "WHITE", S), (1185, 325, "NOISE/EXT", L),
    (1543, 340, "VCA MODE", L), (1543, 361, "FAST", S), (1543, 431, "SLOW", S), (1662, 325, "DECAY", L), (1820, 325, "VOLUME", L),
    (178, 499, "FREQUENCY", L), (318, 513, "SHAPE", L), (318, 534, "~square", S), (318, 605, "~tri", S),
    (455, 499, "ENVELOPE", L), (418, 621, "–", S), (494, 621, "+", S),
    (595, 513, "HARD SYNC", L), (595, 535, "ON", S), (595, 605, "OFF", S), (733, 499, "LEVEL", L), (908, 499, "1-2 FM AMT", L),
    (1067, 513, "VCF", L), (1067, 535, "HP", S), (1067, 605, "LP", S), (1185, 499, "CUTOFF", L),
    (1128, 532, "200Hz", S), (1250, 532, "2kHz", S), (1135, 622, "20Hz", S), (1240, 622, "20kHz", S),
    (1345, 499, "RESONANCE", L), (1503, 499, "DECAY", L), (1662, 499, "ENVELOPE", L), (1623, 621, "–", S), (1700, 621, "+", S),
    (1820, 499, "NOISE/VCF MOD", L),
    (178, 693, "TEMPO", L), (318, 707, "CLOCK", L), (318, 729, "MPC", S), (357, 764, "NOTE", 14), (318, 800, "INT", S),
    (456, 684, "SCALE", L), (428, 705, "1/32", S), (484, 705, "1/4T", S), (400, 725, "1/16", S), (513, 725, "1/8T", S),
    (392, 750, "1/8", S), (527, 750, "1/16T", S), (393, 778, "1/4", S), (530, 778, "1/32T", S),
    (618, 735, "PITCH", L), (624, 909, "VEL", L),
    (369, 870, "TRIGGER", L), (456, 860, "PLAY/\nSTOP", L), (543, 870, "ADVANCE", L),
]
# (bar's left, right, top, bottom, title)
BARS = [(78, 818, 285, 307, "OSCILLATOR (VCO 1)"), (824, 995, 285, 307, "EG (VCO 1&2)"), (1005, 1262, 285, 307, "NOISE"),
        (1268, 1475, 285, 307, ""), (1481, 1922, 285, 307, "OUTPUT (VCA)"),
        (78, 995, 459, 481, "OSCILLATOR (VCO 2)"), (1005, 1922, 459, 481, "FILTER (VCF)"), (78, 1922, 642, 664, "SEQUENCER")]
# the panel's black fields between the bars (left, top, right, bottom)
FIELDS = [(78, 307, 818, 455), (824, 307, 995, 455), (1005, 307, 1262, 455), (1268, 307, 1475, 455), (1481, 307, 1922, 455),
          (78, 481, 995, 632), (1005, 481, 1922, 632), (78, 664, 1922, 975)]
KEYS = [("Trigger", 369), ("Play/Stop", 456), ("Advance", 543)]

# the patch bay
JACK_X = [452, 567, 682, 797, 912, 1027, 1142, 1257, 1372, 1487, 1602, 1717, 1832]
JACK_LABEL_Y, JACK_Y = (110, 195), (152, 237)
BAY = [  # (column, row, label, input?)
    (0, 0, "OSC 1 CV", True), (1, 0, "OSC 2 CV", True), (2, 0, "OSC DECAY", True), (3, 0, "ADV/CLOCK", True),
    (4, 0, "TRIGGER", True), (5, 0, "VELOCITY", True), (6, 0, "NOISE LEVEL", True),
    (7, 0, "OSC 1", False), (8, 0, "OSC 2", False), (9, 0, "OSC EG", False), (10, 0, "TRIGGER", False), (11, 0, "VELOCITY", False),
    (12, 0, "PHONES", False),
    (0, 1, "1-2 FM AMT", True), (1, 1, "EXT AUDIO", True), (2, 1, "TEMPO", True), (3, 1, "PLAY/STOP", True),
    (4, 1, "VCF MOD", True), (5, 1, "VCF DECAY", True), (6, 1, "VCA CV", True), (7, 1, "VCA DECAY", True),
    (8, 1, "PITCH", False), (9, 1, "VCF EG", False), (10, 1, "VCA", False), (11, 1, "VCA EG", False),
]
# a cable's source and destination choices (by the parameters' order) on the bay's jacks
SRC_JACK = {1: (7, 0), 2: (8, 0), 3: (9, 0), 4: (10, 0), 5: (11, 0), 6: (8, 1), 7: (9, 1), 8: (10, 1), 9: (11, 1)}
DST_JACK = {1: (0, 0), 2: (1, 0), 3: (2, 0), 4: (3, 0), 5: (4, 0), 6: (5, 0), 7: (6, 0),
            8: (0, 1), 9: (1, 1), 10: (2, 1), 11: (3, 1), 12: (4, 1), 13: (5, 1), 14: (6, 1), 15: (7, 1)}
SCALE_ANGLES = [-105 + 30 * k for k in range(8)]


# ------------------------------------------------------------------------------------------------ JSON helpers
class O(list):
    pass


def obj(*pairs):
    return O(pairs)


def dumps(o):
    if isinstance(o, O):
        return "{" + ", ".join(json.dumps(k) + ": " + dumps(v) for k, v in o) + "}"
    if isinstance(o, (list, tuple)):
        return "[" + ", ".join(dumps(v) for v in o) + "]"
    return json.dumps(o)


def argb(rgb, a=255):
    return "%02x%02x%02x%02x" % (a, rgb[0], rgb[1], rgb[2])


TRANSPARENT = obj(("version", 1), ("focussed", obj(("version", 1), ("colour", "0"), ("image", ""))),
                  ("unfocussed", obj(("version", 1), ("colour", "0"), ("image", ""))))


def bounds(rect, focus="No", invalid="Show", when="Always", cond=None):
    items = [("version", 2 if cond else 1), ("acceptsHWFocus", focus), ("showWhenDataModelInvalid", invalid),
             ("whenVisible", when), ("boundsType", "Absolute"), ("bounds", "%g %g %g %g" % tuple(round(v) for v in rect))]
    if cond:
        items.append(("additionalInvalidatingHandles", [cond]))
    return obj(*items)


def entry(name, typ, data, rect, remap=None, **kw):
    return obj(("version", 2),
               ("componentData", obj(("version", 1), ("name", name), ("type", typ), ("data", data))),
               ("handle remapping", obj(("version", 1), ("map", [obj(("key", k), ("value", v)) for k, v in (remap or [])]))),
               ("bounds", bounds(rect, **kw)))


def action(on, handler, extra=""):
    return obj(("version", 1), ("onAction", on), ("handler", handler), ("handleName", "Data"), ("additionalData", extra))


def component(children, overlay=None, qlink=True):
    acts = [action("Mouse Down", "Q-Link")] if qlink else []
    if overlay:
        acts += [action("Double Click", "Show Overlay", overlay), action("Enter Pressed", "Show Overlay", overlay)]
    return obj(("version", 2), ("actions", acts), ("backgroundData", TRANSPARENT), ("ignoreMousePresses", False),
               ("disableCoarseDataWheel", False), ("componentsData", children))


def text_style(height, colour, just, style="SemiBold", case="Original"):
    return obj(("version", 1), ("font", obj(("version", 1), ("name", "Titillium Web"), ("style", style), ("height", float(height)))),
               ("colour", colour), ("justification", just), ("case", case))


def label(kind, rect, height, colour, just, style="SemiBold"):
    data = O([("version", 1), ("textStyle", text_style(height, colour, just, style)), ("type", kind), ("handleName", "Data")])
    return entry(kind.lower(), "Label", data, rect)


PREV_COND = []


def image(name, file, rect, cond=None):
    if cond:
        PREV_COND.append((file, rect, cond))
    return entry(name, "Image", obj(("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", file)), rect, cond=cond)


def focus_ring(w, h):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "14ffffff"), ("outlineColour", argb(FOCUS)),
                                       ("backgroundInset", 2.0), ("outlineThickness", 2.0)),
                 (0, 0, w, h), when="WhenFocussed")


def knob_overlay(polarity):
    focus_lost = [obj(("version", 1), ("onAction", "Focus Lost"), ("handler", "Focus Lost"), ("handleName", "Focus Lost"), ("additionalData", ""))]
    data = O([("version", 2), ("version", 1), ("actions", focus_lost), ("overlayType", "Knob With Header"), ("scaleType", "Linear"),
              ("polarityType", polarity), ("showMinusSign", True), ("handleName", "Data")])
    dark = obj(("version", 1), ("focussed", obj(("version", 1), ("colour", "ff1e1d1e"), ("image", ""))),
               ("unfocussed", obj(("version", 1), ("colour", "ff1e1d1e"), ("image", ""))))
    return obj(("version", 2), ("actions", []), ("backgroundData", dark), ("ignoreMousePresses", True), ("disableCoarseDataWheel", False),
               ("componentsData", [entry("overlay", "KnobOverlay", data, (0, 0, 1280, 800))]))


def film(name, strip, frames, rect):
    return entry(name, "Knob", obj(("version", 2), ("knobType", "FilmStrip"), ("filmStrip", strip), ("numFrames", frames),
                                   ("invert", False), ("handleName", "Data")), rect)


def button(name, on, off, k, n, rect):
    return entry(name, "Button", obj(("version", 2), ("onImage", on), ("offImage", off), ("buttonId", k),
                                     ("numButtonsInGroup", n), ("handleName", "Data"), ("gestureBehaviour", "Instant")), rect)


# ------------------------------------------------------------------------------------------------ drawing
def pil():
    global Image, ImageDraw, ImageFont, ImageFilter
    from PIL import Image, ImageDraw, ImageFont, ImageFilter  # noqa: F401


def font_path(kind):
    base = "/usr/share/fonts/truetype/"
    cands = {"bold": [base + "roboto/unhinted/RobotoCondensed-Bold.ttf", base + "dejavu/DejaVuSansCondensed-Bold.ttf"],
             "black": [base + "roboto/unhinted/RobotoTTF/Roboto-Black.ttf", base + "dejavu/DejaVuSans-Bold.ttf"],
             "reg": [base + "roboto/unhinted/RobotoCondensed-Regular.ttf", base + "dejavu/DejaVuSansCondensed.ttf"],
             "medium": [base + "roboto/unhinted/RobotoCondensed-Medium.ttf", base + "dejavu/DejaVuSansCondensed-Bold.ttf"]}[kind]
    for p in cands:
        if os.path.isfile(p):
            return p
    raise SystemExit("make_skin.py: no TrueType font found (install fonts-roboto or fonts-dejavu)")


_fonts = {}


def font(kind, size):
    k = (kind, int(round(size * SS)))
    if k not in _fonts:
        _fonts[k] = ImageFont.truetype(font_path(kind), max(4, k[1]))
    return _fonts[k]


def sc(*v):
    return tuple(int(round(x * SS)) for x in v)


def icon(d, kind, cx, cy, s, col=SILK):
    """the panel's wave pictures: a pulse (square) and a triangle, centred at (cx, cy), s about a capital's height"""
    w, h = s * 1.0, s * 0.85
    lw = max(1, int(round(s * 0.16 * SS)))
    x0, x1, y0, y1 = cx - w / 2, cx + w / 2, cy - h / 2, cy + h / 2
    if kind == "square":
        pts = [(x0 - w * 0.15, y1), (x0 + w * 0.15, y1), (x0 + w * 0.15, y0), (x1 - w * 0.15, y0), (x1 - w * 0.15, y1), (x1 + w * 0.15, y1)]
    else:
        pts = [(x0, y1), (cx, y0), (x1, y1)]
    d.line([sc(*p) for p in pts], fill=col + (255,), width=lw, joint="curve")


def text(d, cx, cy, t, size, col=SILK, kind="bold", anchor="mm"):
    """a legend or an icon (~name), lines centred on (cx, cy)"""
    lines = t.split("\n")
    lh = size * 1.0
    y = cy - lh * (len(lines) - 1) / 2
    for ln in lines:
        if ln.startswith("~"):
            icon(d, ln[1:], cx, y, size * 0.95, col)
        else:
            d.text(sc(cx, y), ln, font=font(kind, size), fill=col + (255,), anchor=anchor)
        y += lh


def grain(img, rect, base, amount, seed):
    """a fine powder-coat texture in a rectangle (page px)"""
    d = ImageDraw.Draw(img)
    rnd = random.Random(seed)
    x0, y0, x1, y1 = [int(v * SS) for v in rect]
    n = int((x1 - x0) * (y1 - y0) * 0.02)
    for _ in range(n):
        x, y = rnd.randrange(x0, max(x0 + 1, x1)), rnd.randrange(y0, max(y0 + 1, y1))
        v = rnd.randint(-amount, amount)
        d.point((x, y), fill=(max(0, base[0] + v), max(0, base[1] + v), max(0, base[2] + v), 255))


def wood(d, x0, x1, y0, y1, seed):
    rnd = random.Random(seed)
    d.rounded_rectangle(sc(x0, y0, x1, y1), radius=int(4 * SS), fill=WOOD + (255,))
    for k in range(int((x1 - x0) * 1.5)):
        x = rnd.uniform(x0 + 1, x1 - 1)
        c = (WOOD[0] + rnd.randint(-14, 16), WOOD[1] + rnd.randint(-9, 9), WOOD[2] + rnd.randint(-6, 6), 255)
        d.line(sc(x, y0 + 2, x + rnd.uniform(-1.5, 1.5), y1 - 2), fill=c, width=max(1, SS // 2))


def jack(d, x, y, r):
    """a 3.5 mm socket seen from above: a black nut, a silver ring, the hole"""
    d.ellipse(sc(x - r, y - r, x + r, y + r), fill=(12, 12, 13, 255))
    d.ellipse(sc(x - r * 0.8, y - r * 0.8, x + r * 0.8, y + r * 0.8), fill=(36, 36, 38, 255))
    d.ellipse(sc(x - r * 0.62, y - r * 0.62, x + r * 0.62, y + r * 0.62), fill=(232, 232, 234, 255))
    d.ellipse(sc(x - r * 0.47, y - r * 0.47, x + r * 0.47, y + r * 0.47), fill=(150, 150, 154, 255))
    d.ellipse(sc(x - r * 0.38, y - r * 0.38, x + r * 0.38, y + r * 0.38), fill=(10, 10, 10, 255))


def din(d, x, y, r):
    d.ellipse(sc(x - r, y - r, x + r, y + r), fill=(180, 180, 184, 255))
    d.ellipse(sc(x - r * 0.9, y - r * 0.9, x + r * 0.9, y + r * 0.9), fill=(70, 70, 72, 255))
    d.ellipse(sc(x - r * 0.8, y - r * 0.8, x + r * 0.8, y + r * 0.8), fill=(18, 18, 19, 255))
    for k in range(5):
        a = math.radians(-180 + 45 * k)
        px, py = x + r * 0.5 * math.cos(a), y + r * 0.5 * math.sin(a) + r * 0.05
        d.ellipse(sc(px - r * 0.09, py - r * 0.09, px + r * 0.09, py + r * 0.09), fill=(190, 190, 190, 255))
    d.rectangle(sc(x - r * 0.12, y + r * 0.6, x + r * 0.12, y + r * 0.8), fill=(150, 150, 154, 255))


def jack_label(d, cx, cy, w, h, t, is_input, size):
    if is_input:
        d.rounded_rectangle(sc(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2), radius=int(h * 0.22 * SS),
                            fill=PINK + (255,), outline=SILK + (255,), width=max(1, int(h * 0.09 * SS)))
    else:
        d.rounded_rectangle(sc(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2), radius=int(h * 0.22 * SS), fill=OUTBOX + (255,))
    d.text(sc(cx, cy), t, font=font("bold", size), fill=SILK + (255,), anchor="mm")


def anvil_logo(d, cx, cy, h, col=PINK, inner=PANEL):
    """ANVIL in squared outline letters (Anvil's own lettering): each stroke drawn wide in colour, then narrow in the
    panel's colour, so the letters are hollow"""
    u = h / 10.0                                   # a letter is 10 units high, 7 wide, 2 apart
    strokes = {
        "A": [[(0, 10), (0, 2.5), (1.5, 0), (5.5, 0), (7, 2.5), (7, 10)], [(0, 5.6), (7, 5.6)]],
        "N": [[(0, 10), (0, 0), (7, 10), (7, 0)]],
        "V": [[(0, 0), (0, 6), (3.5, 10), (7, 6), (7, 0)]],
        "I": [[(1.5, 0), (1.5, 10)]],
        "L": [[(0, 0), (0, 10), (6.5, 10)]],
    }
    widths = {"A": 7, "N": 7, "V": 7, "I": 3, "L": 6.5}
    total = sum(widths[c] for c in "ANVIL") + 2 * 4
    x = cx - total * u / 2
    for pass_, (wd, c) in enumerate(((1.9 * u, col), (0.75 * u, inner))):
        xx = x
        for ch in "ANVIL":
            for st in strokes[ch]:
                pts = [sc(xx + px * u, cy - 5 * u + py * u) for px, py in st]
                d.line(pts, fill=c + (255,), width=max(1, int(wd * SS)), joint="curve")
                for p in pts:                      # round caps
                    r = wd * SS / 2
                    d.ellipse((p[0] - r, p[1] - r, p[0] + r, p[1] + r), fill=c + (255,))
            xx += (widths[ch] + 2) * u


def anvil_emblem(d, cx, cy, s, col=SILK):
    """an anvil, seen from the side, in white lines (the emblem)"""
    lw = max(1, int(s * 0.07 * SS))
    pts = [(-0.95, -0.42), (0.75, -0.42), (0.85, -0.3), (0.45, -0.1), (0.25, 0.08), (0.25, 0.3), (0.5, 0.42), (0.5, 0.52),
           (-0.5, 0.52), (-0.5, 0.42), (-0.25, 0.3), (-0.25, 0.08), (-0.55, -0.12), (-0.95, -0.22)]
    d.line([sc(cx + x * s, cy + y * s) for x, y in pts + [pts[0]]], fill=col + (255,), width=lw, joint="curve")
    # the spark over the face
    for a in (-60, -30, 0):
        r0, r1 = s * 0.18, s * 0.34
        ang = math.radians(a - 90)
        bx, by = cx + 0.45 * s, cy - 0.55 * s
        d.line(sc(bx + r0 * math.cos(ang), by + r0 * math.sin(ang), bx + r1 * math.cos(ang), by + r1 * math.sin(ang)),
               fill=col + (255,), width=lw)


# ------------------------------------------------------------------------------------------------ strips and pictures
def knob_strip(size):
    """knob_<size>.png: a smooth black knob with a light line, turned through 300 degrees"""
    name = "knob_%d.png" % size
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return name
    body = knob_body(size)
    S4 = 4
    N = size * S4
    c, R = N / 2, N * 0.44
    strip = Image.new("RGBA", (size, size * KNOB_FRAMES), (0, 0, 0, 0))
    for f in range(KNOB_FRAMES):
        ang = math.radians(-150.0 + 300.0 * f / (KNOB_FRAMES - 1.0))
        im = body.copy()
        pointer(im, c, R, ang, N)
        strip.paste(im.resize((size, size), Image.LANCZOS), (0, f * size))
    strip.save(path, optimize=True)
    return name


def scale_strip(size):
    """scale_<size>.png: the SCALE switch's knob at its eight positions"""
    name = "scale_%d.png" % size
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return name
    body = knob_body(size)
    N = size * 4
    c, R = N / 2, N * 0.44
    strip = Image.new("RGBA", (size, size * 8), (0, 0, 0, 0))
    for f, a in enumerate(SCALE_ANGLES):
        im = body.copy()
        pointer(im, c, R, math.radians(a), N)
        strip.paste(im.resize((size, size), Image.LANCZOS), (0, f * size))
    strip.save(path, optimize=True)
    return name


def knob_body(size):
    S4 = 4
    N = size * S4
    c, R = N / 2, N * 0.44
    body = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    sh = Image.new("L", (N, N), 0)
    ImageDraw.Draw(sh).ellipse((c - R + N * 0.015, c - R + N * 0.04, c + R + N * 0.015, c + R + N * 0.04), fill=210)
    sh = sh.filter(ImageFilter.GaussianBlur(N * 0.025))
    body.paste((0, 0, 0, 255), (0, 0), sh)
    cap = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    cp = cap.load()
    for y in range(int(c - R) - 1, int(c + R) + 2):
        for x in range(int(c - R) - 1, int(c + R) + 2):
            dx, dy = (x + 0.5 - c) / R, (y + 0.5 - c) / R
            rr = dx * dx + dy * dy
            if rr > 1.0:
                continue
            v = 30 + 16 * max(0.0, -(dx * 0.6 + dy * 0.8)) * (1 - rr * 0.6)
            if rr > 0.86:                              # the rim: lit at the top, dark below
                v = 40 + 34 * max(0.0, -(dx * 0.5 + dy * 0.86))
            edge = 1.0 if rr < 0.97 else max(0.0, (1.0 - rr) / 0.03)
            cp[x, y] = (int(v), int(v), int(v + 2), int(255 * edge))
    body.alpha_composite(cap)
    return body


def pointer(im, c, R, ang, N):
    dd = ImageDraw.Draw(im)
    dd.line([(c + R * 0.42 * math.sin(ang), c - R * 0.42 * math.cos(ang)), (c + R * 0.9 * math.sin(ang), c - R * 0.9 * math.cos(ang))],
            fill=(214, 214, 210, 255), width=int(N * 0.06))


def lever_images(w, h, pos, W=None, H=None, dy=0):
    """a chrome toggle's lever in one position's cell (pos: "up", "mid", "down"), and an empty cell.
    W x H is the touch cell (bigger than the lever's w x h cell); the lever's cell sits centred across it, dy from its top."""
    W, H = W or w, H or h
    on = "lever_%s_%d_%d_%d_%d_%d.png" % (pos, w, h, W, H, dy)
    off = "none_%d_%d.png" % (W, H)
    if not os.path.exists(os.path.join(OUT, on)):
        S4 = 4
        im = Image.new("RGBA", (w * S4, h * S4), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        cx = w * S4 / 2
        bw = w * S4 * 0.42
        def chrome(y0, y1):
            # a bat handle: a rounded bar, lit down its left side
            for i in range(int(bw)):
                t = i / bw
                v = int(120 + 130 * math.sin(math.pi * (0.15 + 0.7 * t)) * (1 - 0.35 * t))
                d.line((cx - bw / 2 + i, y0 + bw / 2, cx - bw / 2 + i, y1 - bw / 2), fill=(v, v, v + 4, 255))
            d.ellipse((cx - bw / 2, y0, cx + bw / 2, y0 + bw), fill=(236, 236, 240, 255), outline=(110, 110, 114, 255), width=S4)
            d.ellipse((cx - bw / 2, y1 - bw, cx + bw / 2, y1), fill=(170, 170, 176, 255))
        if pos == "up":
            chrome(h * S4 * 0.02, h * S4)
        elif pos == "down":
            chrome(0, h * S4 * 0.98)
            d.ellipse((cx - bw / 2, h * S4 * 0.98 - bw, cx + bw / 2, h * S4 * 0.98), fill=(236, 236, 240, 255), outline=(110, 110, 114, 255), width=S4)
        else:
            r = bw * 0.62
            cy = h * S4 / 2
            d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(226, 226, 230, 255), outline=(100, 100, 104, 255), width=S4)
            d.ellipse((cx - r * 0.5, cy - r * 0.6, cx + r * 0.1, cy - r * 0.05), fill=(255, 255, 255, 200))
        cell = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        cell.alpha_composite(im.resize((w, h), Image.LANCZOS), ((W - w) // 2, dy))
        cell.save(os.path.join(OUT, on))
        Image.new("RGBA", (W, H), (0, 0, 0, 0)).save(os.path.join(OUT, off))
    return on, off


def bezel(d, x, y, r):
    """a toggle's round bezel: a dark nut with a lit edge"""
    d.ellipse(sc(x - r, y - r, x + r, y + r), fill=(58, 58, 60, 255))
    d.ellipse(sc(x - r * 0.86, y - r * 0.86, x + r * 0.86, y + r * 0.86), fill=(22, 22, 23, 255))
    d.ellipse(sc(x - r * 0.5, y - r * 0.5, x + r * 0.5, y + r * 0.5), fill=(70, 70, 72, 255))
    d.ellipse(sc(x - r * 0.36, y - r * 0.36, x + r * 0.36, y + r * 0.36), fill=(30, 30, 31, 255))


def led_image(name, r, colour, lit):
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return
    S4 = 4
    size = led_size(r, lit)
    N = size * S4
    im = Image.new("RGBA", (N, N), colour + (0,) if lit else (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    c = N / 2
    if lit:
        glow = Image.new("L", (N, N), 0)
        ImageDraw.Draw(glow).ellipse((c - r * S4 * 1.9, c - r * S4 * 1.9, c + r * S4 * 1.9, c + r * S4 * 1.9), fill=130)
        glow = glow.filter(ImageFilter.GaussianBlur(r * S4 * 0.7))
        im.putalpha(glow)
        d = ImageDraw.Draw(im)
        d.ellipse((c - r * S4, c - r * S4, c + r * S4, c + r * S4), fill=colour + (255,))
        d.ellipse((c - r * S4 * 0.55, c - r * S4 * 0.6, c + r * S4 * 0.1, c - r * S4 * 0.05), fill=(255, 230, 220, 170))
    else:
        d.ellipse((c - r * S4, c - r * S4, c + r * S4, c + r * S4), fill=colour + (255,))
        d.ellipse((c - r * S4 * 0.55, c - r * S4 * 0.6, c + r * S4 * 0.1, c - r * S4 * 0.05), fill=(255, 255, 255, 50))
    im.resize((size, size), Image.LANCZOS).save(path)
    return size


def led_size(r, lit):
    return int(math.ceil(r * 5.6 + 4)) if lit else int(math.ceil(r * 2 + 2))


def key_images(w, h):
    """the red rubber keys: lit (bright, glowing within) and dark"""
    on, off = "key_%d_%d_on.png" % (w, h), "key_%d_%d_off.png" % (w, h)
    if os.path.exists(os.path.join(OUT, on)):
        return on, off
    S4 = 4
    for name, lit in ((on, True), (off, False)):
        im = Image.new("RGBA", (w * S4, h * S4), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.rounded_rectangle((0, 0, w * S4 - 1, h * S4 - 1), radius=4 * S4, fill=(28, 6, 6, 255))
        m = 4 * S4
        inner = Image.new("RGBA", (w * S4, h * S4), (0, 0, 0, 0))
        di = ImageDraw.Draw(inner)
        top, mid = ((255, 70, 60), (215, 20, 22)) if lit else ((120, 26, 24), (82, 14, 14))
        for y in range(m, h * S4 - m):
            t = (y - m) / float(h * S4 - 2 * m)
            k = 1 - abs(t - 0.45) * 1.4
            c = tuple(int(mid[i] + (top[i] - mid[i]) * max(0.0, k) * 0.6) for i in range(3))
            di.line((m, y, w * S4 - m, y), fill=c + (255,))
        mask = Image.new("L", im.size, 0)
        ImageDraw.Draw(mask).rounded_rectangle((m, m, w * S4 - m, h * S4 - m), radius=3 * S4, fill=255)
        im.paste(inner, (0, 0), mask)
        if lit:
            g = Image.new("RGBA", im.size, (255, 120, 100, 0))
            ga = Image.new("L", im.size, 0)
            ImageDraw.Draw(ga).ellipse((w * S4 * 0.2, h * S4 * 0.2, w * S4 * 0.8, h * S4 * 0.75), fill=90)
            g.putalpha(ga.filter(ImageFilter.GaussianBlur(w * S4 * 0.12)))
            im.alpha_composite(g)
        im.resize((w, h), Image.LANCZOS).save(os.path.join(OUT, name))
    return on, off


def plug_image(size, colour):
    """plug_<size>_<rgb>.png: a patch cable's plug in a socket, seen from above (its coloured sleeve, ribbed)"""
    name = "plug_%d_%02x%02x%02x.png" % (size, colour[0], colour[1], colour[2])
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return name
    S4 = 4
    N = size * S4
    c = N / 2
    im = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    sh = Image.new("L", (N, N), 0)
    ImageDraw.Draw(sh).ellipse((c - N * 0.46, c - N * 0.42, c + N * 0.48, c + N * 0.5), fill=150)
    im.paste((0, 0, 0, 255), (0, 0), sh.filter(ImageFilter.GaussianBlur(N * 0.03)))
    R_ = N * 0.44
    dark = tuple(int(v * 0.5) for v in colour)
    for i in range(40):
        a0 = 360.0 * i / 40
        lit = 0.62 + 0.38 * math.cos(math.radians(a0 - 315))
        col = tuple(min(255, int(v * lit)) for v in colour)
        pts = [(c, c)] + [(c + R_ * math.sin(math.radians(a0 + t * 3)), c - R_ * math.cos(math.radians(a0 + t * 3))) for t in range(4)]
        d.polygon(pts, fill=col + (255,))
    d.ellipse((c - R_ * 0.64, c - R_ * 0.64, c + R_ * 0.64, c + R_ * 0.64), fill=dark + (255,))
    d.ellipse((c - R_ * 0.5, c - R_ * 0.5, c + R_ * 0.5, c + R_ * 0.5), fill=colour + (255,))
    d.ellipse((c - R_ * 0.18, c - R_ * 0.18, c + R_ * 0.18, c + R_ * 0.18), fill=(30, 30, 32, 255))
    d.ellipse((c - R_ * 0.42, c - R_ * 0.44, c - R_ * 0.05, c - R_ * 0.16), fill=(255, 255, 255, 80))
    im.resize((size, size), Image.LANCZOS).save(path)
    return name


def text_button(name, w, h, t, lit, size):
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return
    S4 = 4
    im = Image.new("RGBA", (w * S4, h * S4), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    fill, ink, edge = (PINK, (255, 255, 255), PINK_LT) if lit else ((44, 44, 46), (150, 150, 154), (70, 70, 74))
    d.rounded_rectangle((S4, S4, w * S4 - S4, h * S4 - S4), radius=6 * S4, fill=fill + (255,), outline=edge + (255,), width=S4 * 2)
    f = ImageFont.truetype(font_path("bold"), int(size * S4))
    d.text((w * S4 / 2, h * S4 / 2), t, font=f, fill=ink + (255,), anchor="mm")
    im.resize((w, h), Image.LANCZOS).save(path)


# ------------------------------------------------------------------------------------------------ a page
class Ctx:
    def __init__(self, index, params, defs):
        self.index, self.params, self.defs = index, params, defs
        self.children, self.prev = [], []

    def bind(self, p):
        return [("Data", "Parameter %d" % self.index[p])]


def place_knob(ctx, d, p, cx, cy, size, bipolar=False, ticks=True, big=False, tick_col=SILK):
    """a knob: its ticks (and a scale arc for the big ones) on the page, the film strip as a control"""
    r = size / 2
    if big:
        ra = r + size * 0.16
        d.arc(sc(cx - ra, cy - ra, cx + ra, cy + ra), 120, 420, fill=tick_col + (255,), width=max(1, int(size * 0.035 * SS)))
        for k in range(11):
            a = math.radians(-150 + 30 * k)
            r0, r1 = ra - size * 0.06, ra + size * 0.07
            d.line(sc(cx + r0 * math.sin(a), cy - r0 * math.cos(a), cx + r1 * math.sin(a), cy - r1 * math.cos(a)),
                   fill=tick_col + (255,), width=max(1, int(size * 0.03 * SS)))
    elif ticks:
        for k in range(11):
            a = math.radians(-150 + 30 * k)
            r0, r1 = r + size * 0.1, r + size * 0.23
            d.line(sc(cx + r0 * math.sin(a), cy - r0 * math.cos(a), cx + r1 * math.sin(a), cy - r1 * math.cos(a)),
                   fill=tick_col + (255,), width=max(1, int(size * 0.028 * SS)))
    strip = knob_strip(size)
    rect = (cx - r, cy - r, size, size)
    cname = "knob_%d_%s" % (size, "bi" if bipolar else "uni")
    if cname not in ctx.defs:
        ctx.defs[cname] = component([focus_ring(size, size), film("knob", strip, KNOB_FRAMES, (0, 0, size, size))],
                                    "knob overlay bipolar" if bipolar else "knob overlay")
    ctx.children.append(entry(p, cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p), focus="Yes"))
    ctx.prev.append(("knob", p, rect, strip, KNOB_FRAMES))


def place_scale(ctx, d, cx, cy, size):
    strip = scale_strip(size)
    rect = (cx - size / 2, cy - size / 2, size, size)
    cname = "scale_%d" % size
    if cname not in ctx.defs:
        ctx.defs[cname] = component([focus_ring(size, size), film("knob", strip, 8, (0, 0, size, size))], "knob overlay")
    ctx.children.append(entry("Scale", cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind("Scale"), focus="Yes"))
    ctx.prev.append(("knob", "Scale", rect, strip, 8))


def place_switch(ctx, d, p, cx, cy, n, r, hit_w, hit_h):
    """a toggle: the bezel on the page; one button per position (touch a position to move the lever there).
    The touch cells are much bigger than the lever (hit_w x hit_h over the whole switch, split between its positions),
    so a finger finds them: touching a position's legend also moves the lever there."""
    bezel(d, cx, cy, r)
    w = int(round(r * 1.3))
    half = r * 1.6                      # the lever's reach from the pivot
    b = 0.0 if n == 2 else r * 0.74     # where the touch cells meet (a 3-way switch's middle cell is 2b tall)
    if n == 3:
        # the pivot boss the levers come out of (the middle lever's ball sits on it)
        d.ellipse(sc(cx - b, cy - b, cx + b, cy + b), fill=(120, 120, 124, 255), outline=(64, 64, 66, 255), width=max(1, SS))
        d.ellipse(sc(cx - b * 0.6, cy - b * 0.7, cx + b * 0.1, cy - b * 0.1), fill=(170, 170, 176, 255))
    hit_w, H = int(round(hit_w)), hit_h / 2
    if n == 2:
        cells = [("up", -H, 0.0, -half, 0.0), ("down", 0.0, H, 0.0, half)]
    else:
        cells = [("up", -H, -b, -half, -b), ("mid", -b, b, -b, b), ("down", b, H, b, half)]
    # a touch target over the whole switch for the Q-Link and its focus (behind the levers)
    hit = (cx - hit_w / 2, cy - H, hit_w, int(round(hit_h)))
    cname = "swfocus_%d_%d" % (round(hit[2]), round(hit[3]))
    if cname not in ctx.defs:
        ctx.defs[cname] = component([focus_ring(round(hit[2]), round(hit[3]))], "knob overlay")
    ctx.children.append(entry(p + " focus", cname, obj(("version", 1), ("handleName", "Data")), hit, remap=ctx.bind(p), focus="Yes"))
    for k, (pos, h0, h1, v0, v1) in enumerate(cells):
        choice = n - 1 - k
        hy0, hh = int(round(cy + h0)), int(round(h1 - h0))
        vh = int(round(v1 - v0))
        on, off = lever_images(w, vh, pos, hit_w, hh, int(round(cy + v0)) - hy0)
        rect = (cx - hit_w / 2, hy0, hit_w, hh)
        cname = "sw_%s_%d_%d_%d_%d_%d_%d" % (pos, w, vh, hit_w, hh, choice, n)
        if cname not in ctx.defs:
            ctx.defs[cname] = component([button("lever", on, off, choice, n, (0, 0, hit_w, hh))], qlink=False)
        ctx.children.append(entry("%s %d" % (p, choice), cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p)))
        ctx.prev.append(("lever", p, rect, choice, n, on))


def place_toggle(ctx, p, on, off, rect, k=1, n=1):
    cname = "btn_%s_%s_%d_%d_%d_%d" % (on[:-4], off[:-4], k, n, round(rect[2]), round(rect[3]))
    if cname not in ctx.defs:
        ctx.defs[cname] = component([button("button", on, off, k, n, (0, 0, rect[2], rect[3]))], qlink=False)
    ctx.children.append(entry("%s %d" % (p, k), cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p)))
    ctx.prev.append(("button", p, rect, on, off, k, n))


def place_value(ctx, p, rect, size, colour, just="centred", touch=True):
    """the parameter's value as text (touch it: the Q-Link, or the overlay knob)"""
    w, h = round(rect[2]), round(rect[3])
    cname = "value_%d_%d_%d_%s_%s" % (w, h, size, colour, just.split()[0])
    if cname not in ctx.defs:
        kids = [focus_ring(w, h)] if touch else []
        ctx.defs[cname] = component(kids + [label("Value", (0, 0, w, h), size, colour, just + " verticallyCentred" if just != "centred" else just, "Bold")],
                                    "knob overlay" if touch else None, qlink=touch)
    ctx.children.append(entry(p + " value", cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p),
                              focus="Yes" if touch else "No"))
    ctx.prev.append(("value", p, rect, size, colour, just))


def step_lights(ctx, img, xs, y, r):
    """the eight step lights: dark ones on the page, a lit one shown while its step plays"""
    on, off = "led_red_%d_on.png" % r, "led_red_%d_off.png" % r
    led_image(on, r, RED_ON, True)
    led_image(off, r, LED_OFF, False)
    so, sf = led_size(r, True), led_size(r, False)
    dark = Image.open(os.path.join(OUT, off)).resize((sf * SS, sf * SS), Image.LANCZOS)
    for k, x in enumerate(xs):
        img.alpha_composite(dark, sc(x - sf / 2, y - sf / 2))
        ctx.children.append(image("step %d" % (k + 1), on, (x - so / 2, y - so / 2, so, so),
                                  cond="IndexedEnabling/%d/8/Parameter %d" % (k, ctx.index["Step"])))


def keys(ctx, d, places, w, h, size):
    """TRIGGER, PLAY/STOP, ADVANCE: lit while they act (PLAY/STOP while the sequencer runs)"""
    on, off = key_images(w, h)
    for (p, x, y) in places:
        d.rounded_rectangle(sc(x - w / 2 - 3, y - h / 2 - 3, x + w / 2 + 3, y + h / 2 + 3), radius=int(5 * SS), fill=(12, 12, 12, 255))
        place_toggle(ctx, p, on, off, (x - w / 2, y - h / 2, w, h))


def plugs(ctx, jack_at, size):
    """each cable's plug in the jack its source and its destination choose (a picture shown under that condition)"""
    for c in range(6):
        img = plug_image(size, CABLES[c])
        for which, table, n in (("From", SRC_JACK, 10), ("To", DST_JACK, 16)):
            p = "Cable %d %s" % (c + 1, which)
            for k, (col, row) in table.items():
                x, y = jack_at(col, row)
                ctx.children.append(image("cable %d %s %d" % (c + 1, which, k), img, (x - size / 2, y - size / 2, size, size),
                                          cond="IndexedEnabling/%d/%d/Parameter %d" % (k, n, ctx.index[p])))


def bay(d, jack_at, label_at, lw, lh, lsize, jr):
    for (col, row, t, is_in) in BAY:
        lx, ly = label_at(col, row)
        jack_label(d, lx, ly, lw, lh, t, is_in, lsize)
        jack(d, *jack_at(col, row), jr)


# ------------------------------------------------------------------------------------------------ F1 PANEL
E = 1280.0 / 1980.0


def P(x, y):
    return ((x - 10) * E, (y - 40) * E)


def draw_panel(ctx, img):
    d = ImageDraw.Draw(img)
    d.rectangle((0, 0, W * SS, H * SS), fill=(20, 16, 18, 255))
    # the enclosure, its texture, the wooden cheeks
    x0, y0 = P(50, 28)
    x1, y1 = P(1950, 1032)
    d.rectangle(sc(x0, max(0, y0), x1, y1), fill=PINK + (255,))
    grain(img, (x0, max(0, y0), x1, min(H, y1)), PINK, 7, 3)
    d = ImageDraw.Draw(img)
    wood(d, *P(10, 0)[:1], P(50, 0)[0], 0, H, 1)
    wood(d, P(1950, 0)[0], P(1990, 0)[0], 0, H, 2)
    # MIDI and the patch bay
    for (x, t) in ((178, "MIDI IN"), (318, "MIDI OUT/THRU")):
        text(d, *P(x, 111), t, 17 * E)
        din(d, *P(x, 195), 50 * E)
    bay(d, lambda c, r: P(JACK_X[c], JACK_Y[r]), lambda c, r: P(JACK_X[c], JACK_LABEL_Y[r]), 104 * E, 21 * E, 15.5 * E, 24 * E)
    jack_label(d, *P(1832, 197), 46 * E, 19 * E, "IN", True, 15 * E)
    jack_label(d, *P(1832, 219), 46 * E, 19 * E, "OUT", False, 15 * E)
    # the black panel, its bars and fields
    a, b = P(70, 276)
    c, e = P(1930, 984)
    d.rounded_rectangle(sc(a, b, c, e), radius=int(4 * SS), fill=(16, 16, 17, 255))
    for (fx0, fy0, fx1, fy1) in FIELDS:
        d.rectangle(sc(*P(fx0, fy0), *P(fx1, fy1)), fill=PANEL + (255,))
    grain(img, (P(70, 276)[0], P(70, 276)[1], P(1930, 984)[0], P(1930, 984)[1]), PANEL, 4, 5)
    d = ImageDraw.Draw(img)
    for (bx0, bx1, by0, by1, t) in BARS:
        ax, ay = P(bx0, by0)
        bx, by = P(bx1, by1)
        for k in range(int((by - ay) * SS)):
            tt = k / max(1.0, (by - ay) * SS)
            col = tuple(int(BAR_LT[i] + (BAR[i] - BAR_LT[i]) * tt) for i in range(3))
            d.line((ax * SS, ay * SS + k, bx * SS, ay * SS + k), fill=col + (255,))
        if t:
            d.text(sc(ax + 8 * E, (ay + by) / 2), t, font=font("medium", 25 * E), fill=SILK + (255,), anchor="lm")
    for i, x in enumerate(STEP_X):
        text(d, *P(x, 653), str(i + 1), 24 * E, kind="medium")
    # legends
    for (x, y, t, s) in LEGENDS:
        text(d, *P(x, y), t, s * E)
    # the CUTOFF's and ENVELOPEs' scales are in the legends; the clock's bracket lines
    lw = max(1, int(2.2 * E * SS))
    for path in ([(180, 812), (180, 824), (318, 824), (318, 815)], [(338, 729), (380, 729), (380, 824), (456, 824), (456, 808)]):
        d.line([sc(*P(*q)) for q in path], fill=SILK + (255,), width=lw, joint="curve")
    d.line([sc(*P(645, 735)), sc(*P(663, 735))], fill=SILK + (255,), width=lw)
    d.line([sc(*P(650, 909)), sc(*P(663, 909))], fill=SILK + (255,), width=lw)
    # the name, the power light, the emblem
    anvil_logo(d, *P(1372, 400), 62 * E)
    pl = "led_amber_%d_on.png" % 5
    led_image(pl, 5, AMBER, True)
    img.alpha_composite(Image.open(os.path.join(OUT, pl)).resize((led_size(5, True) * SS,) * 2, Image.LANCZOS),
                        sc(P(1372, 338)[0] - led_size(5, True) / 2, P(1372, 338)[1] - led_size(5, True) / 2))
    d = ImageDraw.Draw(img)
    anvil_emblem(d, *P(178, 882), 66 * E)
    text(d, *P(178, 938), "anvil", 30 * E, kind="black")
    # the controls
    for (kind, p, x, y, extra) in CONTROLS:
        cx, cy = P(x, y)
        if kind == "K":
            size = int(round((96 if extra == "big" else 86) * E)) // 2 * 2
            place_knob(ctx, d, p, cx, cy, size, bipolar=(extra == "bi"), big=(extra == "big"))
        elif kind == "SC":
            place_scale(ctx, d, cx, cy, int(round(86 * E)) // 2 * 2)
        else:
            place_switch(ctx, d, p, cx, cy, extra, 21 * E, 56, 72)
    step_lights(ctx, img, [P(x, LED_Y)[0] for x in STEP_X], P(0, LED_Y)[1], 6)
    keys(ctx, d, [(p, *P(x, 920)) for p, x in KEYS], int(round(78 * E)), int(round(70 * E)), 0)
    # the program: its name in the bar over the name (touch it to choose one)
    bx0, by0 = P(1272, 287)
    bx1, by1 = P(1471, 305)
    place_value(ctx, "Program View", (bx0, by0, bx1 - bx0, by1 - by0), 12, argb(SILK), touch=False)
    defs_touch = "program_touch_%d_%d" % (round(bx1 - bx0), round(by1 - by0))
    if defs_touch not in ctx.defs:
        ctx.defs[defs_touch] = component([focus_ring(round(bx1 - bx0), round(by1 - by0))], "knob overlay")
    ctx.children.append(entry("program", defs_touch, obj(("version", 1), ("handleName", "Data")), (bx0, by0, bx1 - bx0, by1 - by0),
                              remap=ctx.bind("Program"), focus="Yes"))
    plugs(ctx, lambda col, row: P(JACK_X[col], JACK_Y[row]), int(round(40 * E)))


def panel_banks():
    def rect(x0, y0, x1, y1):
        a, b = P(x0, y0)
        c, e = P(x1, y1)
        return (a, b, c - a, e - b)
    return [(rect(78, 285, 995, 455), ["VCO1 Frequency", "VCO1 Envelope", "VCO1 Level", "VCO EG Decay"]),
            (rect(1005, 285, 1922, 455), ["Noise/Ext", "VCA Decay", "Volume", "Noise/VCF Mod"]),
            (rect(78, 459, 995, 632), ["VCO2 Frequency", "VCO2 Envelope", "VCO2 Level", "1-2 FM Amt"]),
            (rect(1005, 459, 1922, 632), ["Cutoff", "Resonance", "VCF Decay", "VCF Envelope"])]


# ------------------------------------------------------------------------------------------------ the other pages' frame
def frame(img, title, keys_hint):
    """the magenta frame of a zoomed page, a black field in it, its bar with the page's name"""
    d = ImageDraw.Draw(img)
    d.rectangle((0, 0, W * SS, H * SS), fill=PINK + (255,))
    grain(img, (0, 0, W, H), PINK, 7, 11)
    d = ImageDraw.Draw(img)
    wood(d, 0, 12, 0, H, 4)
    wood(d, W - 12, W, 0, H, 5)
    return d


def field(img, d, rect, title=None, steps=None):
    x0, y0, x1, y1 = rect
    d.rounded_rectangle(sc(x0 - 4, y0 - 4, x1 + 4, y1 + 4), radius=int(5 * SS), fill=(16, 16, 17, 255))
    d.rectangle(sc(x0, y0, x1, y1), fill=PANEL + (255,))
    grain(img, (x0, y0, x1, y1), PANEL, 4, int(x0 + y0))
    d = ImageDraw.Draw(img)
    if title is not None:
        for k in range(28 * SS):
            t = k / (28.0 * SS)
            col = tuple(int(BAR_LT[i] + (BAR[i] - BAR_LT[i]) * t) for i in range(3))
            d.line((x0 * SS, y0 * SS + k, x1 * SS, y0 * SS + k), fill=col + (255,))
        d.text(sc(x0 + 10, y0 + 14), title, font=font("medium", 19), fill=SILK + (255,), anchor="lm")
    return d


# ------------------------------------------------------------------------------------------------ F2 SEQUENCER
SEQ_X = [394 + 113 * i for i in range(8)]


def draw_sequencer(ctx, img):
    d = frame(img, "SEQUENCER", None)
    d = field(img, d, (24, 18, 1256, 610), "SEQUENCER")
    for i, x in enumerate(SEQ_X):
        text(d, x, 32, str(i + 1), 19, kind="medium")
    # TEMPO, CLOCK, SCALE
    text(d, 92, 82, "TEMPO", 18)
    place_knob(ctx, d, "Tempo", 92, 160, 90, big=True)
    place_value(ctx, "Tempo", (42, 222, 100, 24), 14, argb((200, 200, 204)), touch=False)
    text(d, 236, 82, "CLOCK", 18)
    text(d, 236, 108, "MPC", 13)
    text(d, 272, 160, "NOTE", 13)
    text(d, 236, 212, "INT", 13)
    place_switch(ctx, d, "Clock", 236, 160, 3, 22, 76, 112)
    text(d, 150, 268, "SCALE", 18)
    sx, sy, sr = 150, 352, 64
    for k, t in enumerate(["1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T", "1/32T"]):
        a = math.radians(SCALE_ANGLES[k])
        text(d, sx + sr * math.sin(a) * (1.18 if k in (0, 7) else 1.0), sy - sr * math.cos(a) + (6 if k in (0, 7) else 0), t, 13)
    place_scale(ctx, d, sx, sy, 76)
    lw = 2 * SS
    d.line([sc(92, 228 + 22), sc(92, 254), sc(236, 254), sc(236, 236)], fill=SILK + (255,), width=lw, joint="curve")
    # the keys
    for (t, x) in (("TRIGGER", 66), ("PLAY/\nSTOP", 158), ("ADVANCE", 250)):
        text(d, x, 470 if "\n" not in t else 462, t, 15)
    keys(ctx, d, [("Trigger", 66, 528), ("Play/Stop", 158, 528), ("Advance", 250, 528)], 78, 70, 0)
    # the steps: PITCH, the lights, VEL; each knob's value under it
    d.line(sc(312, 60, 312, 596), fill=(60, 62, 70, 255), width=SS)
    text(d, 344, 170, "PITCH", 15)
    text(d, 344, 448, "VEL", 15)
    for i, x in enumerate(SEQ_X):
        place_knob(ctx, d, "Pitch %d" % (i + 1), x, 160, 70, bipolar=True)
        place_value(ctx, "Pitch %d" % (i + 1), (x - 52, 214, 104, 22), 14, argb((200, 200, 204)), touch=False)
        place_knob(ctx, d, "Vel %d" % (i + 1), x, 438, 70)
        place_value(ctx, "Vel %d" % (i + 1), (x - 52, 492, 104, 22), 14, argb((200, 200, 204)), touch=False)
    step_lights(ctx, img, SEQ_X, 318, 8)
    d = ImageDraw.Draw(img)
    anvil_logo(d, 640, 574, 24, PINK, PANEL)
    text(d, 1000, 574, "F2: the eight steps.  Each row: the four Q-Links.", 13, (150, 150, 154), kind="reg")
    return d


def sequencer_banks():
    return [((340, 104, 452, 140), ["Pitch 1", "Pitch 2", "Pitch 3", "Pitch 4"]),
            ((796, 104, 452, 140), ["Pitch 5", "Pitch 6", "Pitch 7", "Pitch 8"]),
            ((340, 382, 452, 140), ["Vel 1", "Vel 2", "Vel 3", "Vel 4"]),
            ((796, 382, 452, 140), ["Vel 5", "Vel 6", "Vel 7", "Vel 8"])]


# ------------------------------------------------------------------------------------------------ F3 PATCH
BAY_E = 0.83


def BQ(x, y):
    return (20 + (x - 400) * BAY_E, 6 + (y - 80) * BAY_E)


def draw_patch(ctx, img, first):
    d = frame(img, "PATCH", None)
    d = ImageDraw.Draw(img)
    # the patch bay across the top, as on the enclosure
    bay(d, lambda c, r: BQ(JACK_X[c], JACK_Y[r]), lambda c, r: BQ(JACK_X[c], JACK_LABEL_Y[r]), 104 * BAY_E, 21 * BAY_E, 14.5 * BAY_E, 24 * BAY_E)
    jack_label(d, *BQ(1832, 197), 46 * BAY_E, 19 * BAY_E, "IN", True, 14 * BAY_E)
    jack_label(d, *BQ(1832, 219), 46 * BAY_E, 19 * BAY_E, "OUT", False, 14 * BAY_E)
    plugs(ctx, lambda col, row: BQ(JACK_X[col], JACK_Y[row]), 34)
    d = field(img, d, (24, 190, 1256, 610), "PATCH CABLES %d-%d" % (first + 1, first + 3))
    text(d, 1090, 204, "F3 again: cables %d-%d" % ((4, 6) if first == 0 else (1, 3)), 14, (210, 210, 214), kind="reg")
    for r in range(3):
        c = first + r
        y = 280 + 112 * r
        if r:
            d.line(sc(40, y - 56, 1240, y - 56), fill=(60, 62, 70, 255), width=SS)
        # the cable's colour and number
        pi = plug_image(46, CABLES[c])
        img.alpha_composite(Image.open(os.path.join(OUT, pi)).resize((46 * SS, 46 * SS), Image.LANCZOS), sc(52, y - 23))
        d = ImageDraw.Draw(img)
        text(d, 140, y, "CABLE %d" % (c + 1), 20)
        # from, to (touch: then turn the Q-Link or the wheel; twice: the overlay), the amount
        for (t, p, x0) in (("FROM", "Cable %d From" % (c + 1), 210), ("TO", "Cable %d To" % (c + 1), 600)):
            text(d, x0 + 36, y, t, 16, (180, 180, 184))
            bx = x0 + 74
            d.rounded_rectangle(sc(bx, y - 26, bx + 270, y + 26), radius=int(6 * SS), fill=(10, 10, 11, 255), outline=(90, 92, 100, 255), width=SS)
            place_value(ctx, p, (bx + 4, y - 22, 262, 44), 24, argb(CABLES[c]))
        d.polygon([sc(560, y - 10), sc(580, y), sc(560, y + 10)], fill=SILK + (255,))
        text(d, 1012, y - 34, "AMOUNT", 14)
        place_knob(ctx, d, "Cable %d Amount" % (c + 1), 1012, y + 8, 54, bipolar=True)
        place_value(ctx, "Cable %d Amount" % (c + 1), (1060, y - 10, 90, 36), 17, argb((200, 200, 204)), "left", touch=False)
        text(d, 978, y + 34, "–", 13)
        text(d, 1046, y + 34, "+", 13)
    return d


def patch_banks(first):
    return [((40, 280 + 112 * r - 54, 1200, 108), ["Cable %d From" % (first + r + 1), "Cable %d To" % (first + r + 1),
                                                     "Cable %d Amount" % (first + r + 1), None]) for r in range(3)]


# ------------------------------------------------------------------------------------------------ F4 SETUP
SETUP_LEFT = [("Note Mode", "NOTES PLAY", ["PLAY", "STEPS"], "Play: a note hits at its pitch (C3 as set).  Steps: C1-G1 play steps 1-8."),
              ("Pitch Range", "PITCH KNOBS' RANGE", ["±5 OCT", "±2 OCT", "±1 OCT"], "How far a step's PITCH knob reaches either side."),
              ("Quantize", "QUANTIZE", ["OFF", "SEMITONES"], "The steps' pitches to the nearest semitone."),
              ("Length", "LENGTH", [str(k) for k in range(1, 9)], "Steps before the sequence starts again.")]
SETUP_RIGHT = [("VCO Reset", "VCO RESET", ["FREE", "RESET"], "Free-running VCOs, or both from the start of their wave at each hit."),
               ("Clock", "CLOCK", ["INT", "NOTE", "MPC"], "INT: TEMPO.  NOTE: each note the next step.  MPC: its tempo, while it plays."),
               ("Scale", "SCALE", ["1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T", "1/32T"], "A step's length.")]


def choice_row(ctx, d, p, title, labels, hint, x0, y, width):
    text(d, x0, y - 30, title, 16, anchor="lm")
    text(d, x0 + width, y - 30, hint, 11.5, (150, 150, 154), kind="reg", anchor="rm")
    n = len(labels)
    gap = 6
    bw = int((width - gap * (n - 1)) / n)
    bh = 44
    for k, t in enumerate(labels):
        on = "tb_%s_%d_%d_%d_on.png" % (p.replace(" ", "").replace("/", ""), k, bw, bh)
        off = on.replace("_on.png", "_off.png")
        size = 17 if bw > 90 else 15
        text_button(on, bw, bh, t, True, size)
        text_button(off, bw, bh, t, False, size)
        place_toggle(ctx, p, on, off, (x0 + k * (bw + gap), y - 4, bw, bh), k, n)


def draw_setup(ctx, img):
    d = frame(img, "SETUP", None)
    d = field(img, d, (24, 18, 1256, 610), "SETUP")
    for i, (p, t, labels, hint) in enumerate(SETUP_LEFT):
        choice_row(ctx, d, p, t, labels, hint, 44, 110 + 118 * i, 580)
    for i, (p, t, labels, hint) in enumerate(SETUP_RIGHT):
        choice_row(ctx, d, p, t, labels, hint, 660, 110 + 118 * i, 576)
    d.line(sc(642, 60, 642, 560), fill=(60, 62, 70, 255), width=SS)
    # TEMPO and the program
    y = 110 + 118 * 3
    text(d, 660, y - 30, "TEMPO (INT)", 16, anchor="lm")
    place_knob(ctx, d, "Tempo", 720, y + 20, 64, big=True)
    place_value(ctx, "Tempo", (774, y + 6, 120, 30), 18, argb((200, 200, 204)), "left", touch=False)
    text(d, 930, y - 30, "PROGRAM", 16, anchor="lm")
    d.rounded_rectangle(sc(930, y - 8, 1236, y + 44), radius=int(6 * SS), fill=(10, 10, 11, 255), outline=(90, 92, 100, 255), width=SS)
    place_value(ctx, "Program View", (936, y - 4, 294, 44), 22, argb(PINK_LT), touch=False)
    pt = "program_touch_%d_%d" % (306, 52)
    if pt not in ctx.defs:
        ctx.defs[pt] = component([focus_ring(306, 52)], "knob overlay")
    ctx.children.append(entry("program", pt, obj(("version", 1), ("handleName", "Data")), (930, y - 8, 306, 52),
                              remap=ctx.bind("Program"), focus="Yes"))
    anvil_logo(d, 640, 588, 24, PINK, PANEL)
    return d


def setup_banks():
    return [((30, 60, 610, 470), ["Note Mode", "Pitch Range", "Quantize", "Length"]),
            ((650, 60, 600, 470), ["VCO Reset", "Clock", "Scale", "Tempo"])]


# ------------------------------------------------------------------------------------------------ F5 EFFECTS
FX_HALF = [(24, 628), (652, 1256)]


def draw_fx(ctx, img):
    d = frame(img, "EFFECTS", None)
    for k, (x0, x1) in enumerate(FX_HALF):
        n = "VCO%d FX" % (k + 1)
        d = field(img, d, (x0, 18, x1, 610), "VCO %d EFFECT" % (k + 1))
        cx = (x0 + x1) / 2
        # the type: its name in a window (touch it, then turn a Q-Link or the data wheel)
        text(d, x0 + 20, 82, "TYPE", 16, anchor="lm")
        text(d, x1 - 20, 82, "38 types, as Noema's", 11.5, (150, 150, 154), kind="reg", anchor="rm")
        d.rounded_rectangle(sc(x0 + 20, 100, x1 - 20, 164), radius=int(6 * SS), fill=(10, 10, 11, 255), outline=(90, 92, 100, 255), width=SS)
        place_value(ctx, n + " Type", (x0 + 26, 104, x1 - x0 - 52, 56), 28, argb(PINK_LT))
        # PRE or POST
        choice_row(ctx, d, n + " Place", "PLACE", ["PRE", "POST"], "", x0 + 20, 238, x1 - x0 - 40)
        text(d, cx, 300, "PRE: between VCO %d and the mixer: the filter and the VCA shape it." % (k + 1), 12.5, (170, 170, 174), kind="reg")
        text(d, cx, 320, "POST: VCO %d at its LEVEL, through the VCA, to the effect; it rings on after." % (k + 1), 12.5, (170, 170, 174), kind="reg")
        # MIX, PARAM 1, PARAM 2
        for j, (p, t) in enumerate(((n + " Mix", "MIX"), (n + " Param 1", "PARAM 1"), (n + " Param 2", "PARAM 2"))):
            x = x0 + (x1 - x0) * (j + 0.5) / 3
            text(d, x, 380, t, 17)
            place_knob(ctx, d, p, x, 458, 84, big=True)
            place_value(ctx, p, (x - 95, 514, 190, 28), 16, argb((200, 200, 204)), touch=False)
        text(d, cx, 584, "Q-Links, bank %d: TYPE, MIX, PARAM 1, PARAM 2" % (k + 1), 12.5, (150, 150, 154), kind="reg")
        d = ImageDraw.Draw(img)
    return d


def fx_banks():
    return [((x0 + 6, 60, x1 - x0 - 12, 520), ["VCO%d FX Type" % (k + 1), "VCO%d FX Mix" % (k + 1), "VCO%d FX Param 1" % (k + 1),
                                               "VCO%d FX Param 2" % (k + 1)]) for k, (x0, x1) in enumerate(FX_HALF)]


# ------------------------------------------------------------------------------------------------ main
def main():
    pil()
    params_path = os.path.join(ROOT, "build", "params.json")
    if not os.path.isfile(params_path):
        raise SystemExit("build/params.json is missing: run the SDK's tools/build.py . --target native first")
    info = json.load(open(params_path))
    params = {p["name"]: p for p in info["params"]}
    index = {n: p["index"] for n, p in params.items()}
    for (_, p, _, _, _) in CONTROLS:
        if p not in index:
            raise SystemExit("make_skin.py: no parameter %r" % p)

    os.makedirs(OUT, exist_ok=True)
    os.makedirs(PREVIEW, exist_ok=True)
    for d_ in (OUT, PREVIEW):
        for f in os.listdir(d_):
            if f.endswith((".png", ".json")):
                os.remove(os.path.join(d_, f))

    defs, tabs, qmaps, previews = {}, [], [], []
    defs["knob overlay"] = knob_overlay("Unipolar")
    defs["knob overlay bipolar"] = knob_overlay("Bipolar")
    pages = [("PANEL", 0, 0, draw_panel, panel_banks()),
             ("SEQUENCER", 1, 0, draw_sequencer, sequencer_banks()),
             ("PATCH 1-3", 2, 0, lambda c, i: draw_patch(c, i, 0), patch_banks(0)),
             ("PATCH 4-6", 2, 1, lambda c, i: draw_patch(c, i, 3), patch_banks(3)),
             ("SETUP", 3, 0, draw_setup, setup_banks()),
             ("EFFECTS", 4, 0, draw_fx, fx_banks())]
    for (name, fn, sub, draw, banks) in pages:
        img = Image.new("RGBA", (W * SS, H * SS), PANEL + (255,))
        ctx = Ctx(index, params, defs)
        start = len(PREV_COND)
        draw(ctx, img)
        bg_name = "page_%s.png" % name.lower().replace(" ", "").replace("-", "_")
        img.resize((W, H), Image.LANCZOS).convert("RGB").save(os.path.join(OUT, bg_name), optimize=True)
        root = obj(("version", 2), ("actions", []),
                   ("backgroundData", obj(("version", 1), ("focussed", obj(("version", 1), ("colour", argb(PANEL)), ("image", ""))),
                                          ("unfocussed", obj(("version", 1), ("colour", argb(PANEL)), ("image", ""))))),
                   ("ignoreMousePresses", False), ("disableCoarseDataWheel", False),
                   ("componentsData", [image("panel", bg_name, (0, 0, W, H))] + ctx.children))
        tabs.append(obj(("version", 1), ("tabName", name), ("fnKeyIndex", fn), ("fnKeySubIndex", sub),
                        ("componentDefinition", root),
                        ("qlinkBoundsData", ["%d %d %d %d" % tuple(round(v) for v in r) for r, _ in banks])))
        ql = {}
        for b, (_, names) in enumerate(banks):
            for c, n in enumerate(names):
                ql[13 + c - 4 * b] = index[n] if n else -1
        qmaps.append(obj(("Tab", fn + 1), ("SubTab", sub + 1), ("Bank Direction", "RowTopDown"),
                         ("Q-Links", O([("Q-Link %d" % q, ql.get(q, -1)) for q in range(1, 17)]))))
        previews.append((bg_name, ctx.prev, PREV_COND[start:]))

    tui = obj(("pageData", obj(
        ("version", 1),
        ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                     ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs.items()]))),
        ("replacementStrings", []),
        ("info", obj(("version", 1), ("type", "CompleteDescription"))),
        ("tabs", tabs))))
    open(os.path.join(OUT, "TUI.json"), "w").write(dumps(tui) + "\n")
    program_qlinks = ["Cutoff", "Resonance", "VCF Decay", "VCF Envelope", "VCO1 Frequency", "VCO1 Envelope", "VCO EG Decay", "VCA Decay",
                      "VCO2 Frequency", "1-2 FM Amt", "Noise/Ext", "Noise/VCF Mod", "VCO1 Level", "VCO2 Level", "Tempo", "Volume"]
    qfile = obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
                ("Screen Mode Q-Links", obj(("version", 4), ("map", qmaps))),
                ("Program Mode Q-Links", O([("Q-Link %d" % (i + 1), index[n]) for i, n in enumerate(program_qlinks)])))
    open(os.path.join(OUT, "Q-Links.json"), "w").write(dumps(qfile) + "\n")
    make_previews(previews, params)
    n_png = len([f for f in os.listdir(OUT) if f.endswith(".png")])
    big = max(Image.open(os.path.join(OUT, f)).size[1] for f in os.listdir(OUT) if f.endswith(".png"))
    print("skins/: %d pages, %d components, %d images (tallest %d px); previews in preview/" % (len(tabs), len(defs), n_png, big))


def cond_true(cond, params_by_index):
    _, k, n, p = cond.split("/")
    v = params_by_index[int(p.split()[1])]["default"]
    return int(round(v * (int(n) - 1))) == int(k)


def make_previews(previews, params):
    by_index = {p["index"]: p for p in params.values()}
    for n, (bg_name, items, conds) in enumerate(previews):
        img = Image.open(os.path.join(OUT, bg_name)).convert("RGBA")
        d = ImageDraw.Draw(img)
        for it in items:
            kind, p, rect = it[0], it[1], it[2]
            x, y, w, h = [int(round(v)) for v in rect]
            v = params[p]["default"] if p in params else 0
            if kind == "knob":
                s = Image.open(os.path.join(OUT, it[3]))
                f = int(round(v * (it[4] - 1)))
                img.alpha_composite(s.crop((0, f * w, w, f * w + w)), (x, y))
            elif kind == "lever":
                choice, nn = it[3], it[4]
                if int(round(v * (nn - 1))) == choice:
                    img.alpha_composite(Image.open(os.path.join(OUT, it[5])), (x, y))
            elif kind == "button":
                on, off, k, nn = it[3], it[4], it[5], it[6]
                lit = (v > 0.5) if nn == 1 else int(round(v * (nn - 1))) == k
                img.alpha_composite(Image.open(os.path.join(OUT, on if lit else off)), (x, y))
            elif kind == "value":
                size, colour, just = it[3], it[4], it[5]
                col = tuple(int(colour[i:i + 2], 16) for i in (2, 4, 6))
                f = ImageFont.truetype(font_path("bold"), int(size * 0.95))
                t = params[p]["display"]
                if just.startswith("left"):
                    d.text((x + 2, y + h / 2), t, font=f, fill=col, anchor="lm")
                else:
                    d.text((x + w / 2, y + h / 2), t, font=f, fill=col, anchor="mm")
        for (file, rect, cond) in conds:
            if cond_true(cond, by_index):
                x, y = int(round(rect[0])), int(round(rect[1]))
                img.alpha_composite(Image.open(os.path.join(OUT, file)), (x, y))
        img.convert("RGB").save(os.path.join(PREVIEW, "%02d_%s" % (n + 1, bg_name[5:])))


if __name__ == "__main__":
    main()
