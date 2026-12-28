# SPDX-License-Identifier: GPL-3.0-only
# The drawings of NBT Dash's screens: the large dial, the small ring round each value's icon, the icons, and the
# particulate filter. Everything is drawn four times as large and scaled down, on a transparent ground: a filled panel
# would show its edge against iDrive's own background (platform/wrapper-page/panel/draw.py).
import math

from PIL import Image, ImageDraw, ImageFilter

from draw import font, GRAY, WHITE

K = 4                                   # drawn this much larger
AMBER, RED, GREEN = "#f5b041", "#ee5252", "#5fcf80"
TRACK, TICK = "#29313b", "#566270"
# an arc runs from its first colour to its second: normal, near the limit, past it
ARCS = (("#1c69b4", "#8fd0ff"), ("#b8741a", "#ffc861"), ("#a3202a", "#ff6a62"))
START, SWEEP = 135, 270                 # degrees, clockwise from three o'clock
DIAL, RING = 220, 60                    # the sizes of the two gauges


def rgb(colour):
    return tuple(int(colour[i:i + 2], 16) for i in (1, 3, 5))


def mix(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(rgb(a), rgb(b)))


def big(w, h):
    return Image.new("RGBA", (w * K, h * K))


def down(image):
    return image.resize((image.width // K, image.height // K), Image.Resampling.LANCZOS)


def arc(image, inset, width, share, colours):
    """the gauge's arc up to its share (0 to 1), from the first colour to the second, with round ends"""
    d = ImageDraw.Draw(image)
    size = image.width
    box = [inset * K, inset * K, size - inset * K - 1, size - inset * K - 1]
    radius, c = size / 2 - (inset + width / 2) * K, size / 2
    steps = max(1, round(share * 90))
    for i in range(steps):
        at = START + SWEEP * share * i / steps
        d.arc(box, at - 0.6, at + SWEEP * share / steps + 0.6, mix(*colours, (i + 1) / 90), width * K)
    for at, t in ((START, 0), (START + SWEEP * share, steps / 90)):
        x, y = c + radius * math.cos(math.radians(at)), c + radius * math.sin(math.radians(at))
        r = width * K / 2
        d.ellipse([x - r, y - r, x + r, y + r], mix(*colours, t))


def glow(image, radius, strength, colour=None):
    """the picture with its own colours, or one colour, blurred beneath it"""
    soft = image.filter(ImageFilter.GaussianBlur(radius * K))
    alpha = soft.getchannel("A").point(lambda a: min(255, round(a * strength)))
    if colour:
        soft = Image.new("RGBA", image.size, colour)
    soft.putalpha(alpha)
    return Image.alpha_composite(soft, image)


def dial_ground(track=TRACK):
    """the large dial without a value: its track, and ticks inside it"""
    image = big(DIAL, DIAL)
    arc(image, 8, 12, 1, (track, track))
    d, c = ImageDraw.Draw(image), DIAL * K / 2
    for i in range(31):
        a = math.radians(START + SWEEP * i / 30)
        long = i % 5 == 0
        outer, inner = 84 * K, (75 if long else 80) * K
        d.line([c + outer * math.cos(a), c + outer * math.sin(a), c + inner * math.cos(a), c + inner * math.sin(a)],
               TICK if long else TRACK, 2 * K)
    return image


def dial(share, colours):
    ground = dial_ground()
    if share <= 0:
        return down(ground)
    fill = big(DIAL, DIAL)
    arc(fill, 8, 12, share, colours)
    a = math.radians(START + SWEEP * share)              # a white mark where the value stands
    c = DIAL * K / 2
    ImageDraw.Draw(fill).line([c + 86 * K * math.cos(a), c + 86 * K * math.sin(a), c + 104 * K * math.cos(a),
                               c + 104 * K * math.sin(a)], WHITE, 3 * K)
    return down(Image.alpha_composite(ground, glow(fill, 3, 0.45)))


def dial_words(colour, sign, lines, sign_y=70):
    """the dial as a sign: a ring in one colour, a sign in its upper half and words in its lower half"""
    image = big(DIAL, DIAL)
    arc(image, 8, 12, 1, (colour, colour))
    image = down(glow(image, 3, 0.35) if colour != TRACK else image)
    if sign:
        stamp(image, sign, DIAL // 2, sign_y, 1.7, colour if colour != TRACK else GRAY)
    d = ImageDraw.Draw(image)
    y = 158 - 13 * (len(lines) - 1)
    for words, size, tint in lines:
        d.text((DIAL // 2, y), words, tint, font=font(size, "Medium"), anchor="ms")
        y += 24
    return image


def ring(share, colours):
    image = big(RING, RING)
    arc(image, 3, 5, 1, (TRACK, TRACK))
    if share > 0:
        arc(image, 3, 5, share, colours)
    return down(image)


# ---------------------------------------------------------------- icons: white lines in a box of 32 x 32


class Pen:
    """draws in the icon's own 32 x 32 units, y down"""

    def __init__(self, scale):
        self.f = scale * K * 2
        n = round(32 * self.f)
        self.mask = Image.new("L", (n, n))
        self.d = ImageDraw.Draw(self.mask)

    def line(self, *points, width=2.2):
        at = [(x * self.f, y * self.f) for x, y in points]
        self.d.line(at, 255, round(width * self.f), joint="curve")
        for x, y in points[0], points[-1]:
            self.dot(x, y, width / 2)

    def dot(self, x, y, r, ink=255):
        self.d.ellipse([(x - r) * self.f, (y - r) * self.f, (x + r) * self.f, (y + r) * self.f], ink)

    def circle(self, x, y, r, width=2.2, a=0, b=360):
        r += width / 2
        self.d.arc([(x - r) * self.f, (y - r) * self.f, (x + r) * self.f, (y + r) * self.f], a, b, 255,
                   round(width * self.f))

    def shape(self, *points, ink=255):
        self.d.polygon([(x * self.f, y * self.f) for x, y in points], ink)

    def wave(self, x, y, length, height=1.6, turns=2):
        self.line(*((x + length * i / 24, y + height * math.sin(math.pi * 2 * turns * i / 24)) for i in range(25)),
                  width=2)

    def drop(self, x, y, r):
        self.dot(x, y, r)
        self.shape((x, y - 2.3 * r), (x + 0.88 * r, y - 0.48 * r), (x - 0.88 * r, y - 0.48 * r))


def thermometer(p, x, top=4, bottom=22):
    p.line((x, top + 1), (x, bottom), width=4.6)
    p.dot(x, bottom + 1, 4.2)


def coolant(p):
    thermometer(p, 16, 3, 18)
    p.line((20, 7), (24, 7), width=2)
    p.line((20, 12), (24, 12), width=2)
    p.wave(2, 23, 8, turns=1)
    p.wave(22, 23, 8, turns=1)
    p.wave(3, 29, 26, turns=3)


def engine_oil(p):
    p.line((3, 13), (8, 13), (11, 16), (20, 16), (28, 11), (29, 13), (22, 25), (10, 25), (10, 16))
    p.line((12, 11), (18, 11))
    p.line((15, 11), (15, 16))
    p.drop(29, 21, 2)


def cog(p, x, y, r):
    for i in range(8):
        a = math.radians(45 * i + 22.5)
        p.line((x + r * math.cos(a), y + r * math.sin(a)), (x + (r + 3) * math.cos(a), y + (r + 3) * math.sin(a)),
               width=4)
    p.circle(x, y, r - 0.6, 2.6)


def gear_oil(p):
    cog(p, 16, 16, 9.5)
    p.drop(16, 18, 3.4)


def boost(p):
    p.circle(15, 18, 9)
    p.line((15, 7.9), (29, 7.9))
    p.line((24.4, 14), (29, 14))
    for i in range(5):
        a = math.radians(72 * i - 90)
        p.line((15 + 1.5 * math.cos(a), 18 + 1.5 * math.sin(a)),
               (15 + 6 * math.cos(a + 0.6), 18 + 6 * math.sin(a + 0.6)), width=1.9)


def intake(p):
    p.line((3, 12), (18, 12))
    p.circle(18, 8, 4, a=-180, b=90)
    p.line((3, 17), (25, 17))
    p.circle(25, 13.4, 3.6, a=-150, b=90)
    p.line((3, 22), (16, 22))
    p.circle(16, 25.5, 3.5, a=-90, b=160)


def oil_press(p):
    p.circle(16, 17, 11.5, a=150, b=390)
    p.line((16, 17), (22, 10))
    p.drop(16, 26.5, 3)


def torque(p):
    p.circle(16, 17, 10, 2.6, a=-200, b=40)
    p.shape((20, 22), (29, 20), (26, 29))
    p.dot(16, 17, 3)


def rail(p):
    p.line((3, 9), (29, 9), width=5)
    for x in (7, 16, 25):
        p.line((x, 10), (x, 19), width=2.4)
        p.shape((x - 2.4, 19), (x + 2.4, 19), (x, 25))
    p.dot(16, 29, 1.3)
    p.dot(7, 29, 1.3)
    p.dot(25, 29, 1.3)


def battery(p):
    p.line((3, 11), (29, 11), (29, 26), (3, 26), (3, 11), (4, 11))
    p.line((8, 7), (11, 7), width=3.4)
    p.line((21, 7), (24, 7), width=3.4)
    p.line((7, 18.5), (12, 18.5))
    p.line((20, 18.5), (25, 18.5))
    p.line((22.5, 16), (22.5, 21))


def outside(p):
    for i in range(6):
        a = math.radians(60 * i - 90)
        at = lambda r, turn=0.0: (16 + r * math.cos(a + turn), 16 + r * math.sin(a + turn))
        p.line((16, 16), at(13), width=2)
        p.line(at(12, 0.33), at(7.5), at(12, -0.33), width=1.8)


def fuel(p):
    p.line((6, 28), (6, 5), (18, 5), (18, 28))
    p.line((3, 28), (21, 28))
    p.line((9.5, 9), (14.5, 9), (14.5, 13.5), (9.5, 13.5), (9.5, 9), width=1.8)
    p.line((18, 17), (22.5, 17), (22.5, 24), (26, 24), (26, 12), (22, 7))


def cabin(p):
    p.dot(12, 6, 3.2)
    p.line((11, 13), (13, 22), (22, 22), (25, 29), width=4)
    p.line((5, 12), (8, 27), (17, 27.5), width=2.2)


def soot(p):
    for x, y, r in ((9, 10, 3.6), (19, 7, 2.4), (25, 13, 3), (16, 17, 4.2), (7, 21, 2.4), (24, 23, 3.8), (14, 27, 2.6)):
        p.dot(x, y, r)


def can(p):
    p.line((8, 9), (24, 9), (27, 13), (27, 21), (24, 25), (8, 25), (5, 21), (5, 13), (8, 9), (9, 9))


def pressure(p):
    p.line((16, 5), (16, 27), width=2.4)
    for side in (-1, 1):
        p.line((16 + 14 * side, 16), (16 + 6 * side, 16))
        p.shape((16 + 3 * side, 16), (16 + 8.5 * side, 11.5), (16 + 8.5 * side, 20.5))


def distance(p):
    p.line((11, 4), (4, 28))
    p.line((21, 4), (28, 28))
    for a, b in ((5, 8), (13, 17), (22, 28)):
        p.line((16, a), (16, b))


def exhaust(p):
    p.line((3, 20), (19, 20), (19, 28), (3, 28))
    p.circle(19, 24, 3.2, a=-90, b=90)
    for x in (7, 14, 21):
        p.line(*((x + 1.7 * math.sin(math.pi * 2 * i / 12), 4 + i) for i in range(12)), width=2)


def warning(p):
    p.line((16, 4), (30, 28), (2, 28), (16, 4), (17, 5.7), width=2.4)
    p.line((16, 12), (16, 20), width=2.6)
    p.dot(16, 24.2, 1.6)


def check(p):
    p.line((5, 17), (13, 25), (28, 7), width=3.6)


def lens(p):
    p.circle(13.5, 13.5, 8.5, 2.6)
    p.line((20.5, 20.5), (28, 28), width=3.4)


def engine(p):
    body = [(9, 11), (20, 11), (23, 14), (25.5, 14), (25.5, 17), (28, 17), (28, 14), (30, 14), (30, 25), (28, 25),
            (28, 22), (25.5, 22), (25.5, 26), (14, 26), (11, 22.5), (6.5, 22.5), (6.5, 14), (9, 14)]
    p.line(*body, body[0], (10, 11), width=2)
    for part in (((14.5, 11), (14.5, 7)), ((10.5, 7), (18.5, 7)), ((6.5, 18), (2.5, 18)), ((2.5, 14), (2.5, 22))):
        p.line(*part, width=2)


ICONS = dict(coolant=coolant, engine_oil=engine_oil, gear_oil=gear_oil, boost=boost, intake=intake, oil_press=oil_press,
             torque=torque, rail=rail, battery=battery, outside=outside, range=fuel, cabin=cabin, soot=soot,
             dpf_dp=pressure, dpf_km=distance, exhaust=exhaust)


def stamp(image, icon, x, y, scale=1.0, colour=WHITE):
    """the icon with its middle at x, y"""
    pen = Pen(scale)
    icon(pen)
    n = round(32 * scale)
    tint = Image.new("RGBA", (n, n), rgb(colour) + (0,))
    tint.putalpha(pen.mask.resize((n, n), Image.Resampling.LANCZOS))
    image.alpha_composite(tint, (x - n // 2, y - n // 2))
    return image


# ---------------------------------------------------------------- the particulate filter

FILTER = (456, 196)                     # the drawing: pipe, can, pipe
CORE = (231, 132)                       # the honeycomb inside the can
CORE_AT = (112, 32)


def filter_shell(burning):
    """the exhaust pipe through the filter's can, cut open; orange and with heat around it while it regenerates"""
    w, h = FILTER
    image = big(w, h)
    d = ImageDraw.Draw(image)
    at = lambda points: [(x * K, y * K) for x, y in points]
    middle = CORE_AT[1] + CORE[1] / 2
    left, right = CORE_AT[0] - 10, CORE_AT[0] + CORE[0] + 10
    top, bottom = CORE_AT[1] - 10, CORE_AT[1] + CORE[1] + 10
    line = "#ff9d45" if burning else "#8b97a5"
    pipe = 20
    outline = [(0, middle - pipe), (left - 44, middle - pipe), (left, top), (right, top), (right + 44, middle - pipe),
               (w, middle - pipe)]
    under = [(x, 2 * middle - y) for x, y in outline]
    for edge in (outline, under):
        d.line(at(edge), line, 3 * K, joint="curve")
    for x in (left, right):                                      # the can's two seams
        d.line(at([(x, top), (x, bottom)]), "#7a4a24" if burning else "#3f4955", 2 * K)
    for x in (12, 32, right + 60, right + 80):                   # the gas flows through
        d.line(at([(x, middle - 7), (x + 8, middle), (x, middle + 7)]), line if x < 100 else "#6b7785", 3 * K,
               joint="curve")
    if burning:
        image = glow(image, 9, 2.6, "#ff6a1a")
    return down(image)


def hexagons():
    """the honeycomb's cells as (column, middle), left to right"""
    r = 11.5
    dx, dy = r * 1.5, r * math.sqrt(3)
    cells = []
    for column in range(int(CORE[0] / dx) + 1):
        x = r + column * dx
        y = dy / 2 + (dy / 2 if column % 2 else 0)
        while x + r <= CORE[0] + 0.5 and y + dy / 2 <= CORE[1] + 0.5:
            cells.append((x, y))
            y += dy
    return cells, r


def filter_core(share, colour):
    """the honeycomb with this share of its cells full of soot, from the inlet on"""
    image = big(*CORE)
    d = ImageDraw.Draw(image)
    cells, r = hexagons()
    # the soot's edge is ragged: a cell fills by its place along the can and a fixed scatter
    order = sorted(range(len(cells)), key=lambda i: cells[i][0] + (i * 37 % 11) * 4)
    full = set(order[:round(len(cells) * share)])
    for i, (x, y) in enumerate(cells):
        points = [((x + (r - 1.6) * math.cos(math.radians(60 * k))) * K, (y + (r - 1.6) * math.sin(math.radians(60 * k))) * K)
                  for k in range(6)]
        if i in full:
            d.polygon(points, mix(*colour, (0.4, 0.65, 0.9)[i * 53 % 7 % 3]))
        else:
            d.line(points + points[:2], "#36404b", round(1.6 * K), joint="curve")
    return down(image)


def fade(width, height, colour=WHITE, upright=False, strength=0.4):
    """a thin line that fades out: at both ends when upright, else to the right"""
    image = Image.new("RGBA", (width, height))
    for i in range(height if upright else width):
        share = 1 - abs(2 * i / height - 1) if upright else 1 - i / width
        ink = rgb(colour) + (round(255 * strength * share),)
        for j in range(width if upright else height):
            image.putpixel((j, i) if upright else (i, j), ink)
    return image
