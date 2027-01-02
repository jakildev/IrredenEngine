#!/usr/bin/env python3
"""Irreden Mono prototype: a parametric 1-bit pixel font.

Every glyph is a short program over integer metrics (body width, cap height,
x-height, descender, stem). Strokes are axis-aligned rectangles; every
non-orthogonal edge is one of the three slopes that step evenly on a pixel
grid (1:2 steep, 1:1, 2:1 shallow). Running the same programs with larger
metrics yields a larger strike with whole-pixel stems, so no size is a blurry
resample of another.
"""

from __future__ import annotations

import math
from dataclasses import dataclass


@dataclass(frozen=True)
class Master:
    name: str
    W: int
    CAP: int
    XH: int
    DESC: int
    s: int
    cx: int = 1
    gap: int = 1
    top: int = 2
    lead: int = 1

    @property
    def adv(self) -> int:
        return self.W + self.gap

    @property
    def line(self) -> int:
        return self.top + self.CAP + self.DESC + self.lead


MASTERS = {
    m.name: m
    for m in [
        Master("7", W=5, CAP=7, XH=5, DESC=2, s=1, cx=1, gap=1, top=1, lead=1),
        Master("8", W=5, CAP=8, XH=6, DESC=2, s=1, cx=1, gap=1, top=1, lead=1),
        Master("10", W=7, CAP=10, XH=7, DESC=3, s=1, cx=2, gap=1, top=2, lead=1),
        Master("10b", W=8, CAP=10, XH=8, DESC=3, s=2, cx=2, gap=2, top=2, lead=1),
        Master("12", W=9, CAP=12, XH=9, DESC=3, s=1, cx=2, gap=1, top=2, lead=3),
        Master("14", W=10, CAP=14, XH=10, DESC=4, s=2, cx=2, gap=2, top=3, lead=3),
        Master("20", W=14, CAP=20, XH=14, DESC=6, s=2, cx=3, gap=2, top=4, lead=2),
        Master("21", W=15, CAP=21, XH=15, DESC=6, s=3, cx=3, gap=3, top=4, lead=5),
        Master("28", W=20, CAP=28, XH=20, DESC=8, s=4, cx=4, gap=4, top=6, lead=6),
    ]
}


def rhu(x: float) -> int:
    return int(math.floor(x + 0.5))


def w45(s: int) -> int:
    return {1: 1, 2: 3, 3: 4, 4: 6}.get(s, rhu(1.414 * s))


def tri(cx: float, cy: float):
    """Pixel offsets (col, row) of a corner triangle cx wide and cy tall."""
    out = []
    if cx <= 0 or cy <= 0:
        return out
    for i in range(int(math.ceil(cx - 1e-9))):
        n = rhu(cy * (cx - i - 0.5) / cx)
        for j in range(max(n, 0)):
            out.append((i, j))
    return out


class G:
    def __init__(self, m: Master):
        self.m = m
        self.px: set[tuple[int, int]] = set()
        self.cuts: set[tuple[int, int]] = set()
        self.fills: set[tuple[int, int]] = set()
        self.W, self.s = m.W, m.s
        self.B = m.CAP
        self.X = m.CAP - m.XH
        self.D = m.CAP + m.DESC
        self.xr = m.W - m.s
        self.xc = (m.W - m.s) // 2
        self.MID = (m.CAP - m.s) // 2
        self.XM = self.X + (m.XH - m.s) // 2
        self.t = m.s
        self.c = (m.cx, 2 * m.cx)
        big = m.cx if m.cx == 1 else rhu(1.5 * m.cx)
        self.cb = (big, 2 * big)
        small = max(1, m.cx - 1)
        self.cs = (small, 2 * small)
        self.ins = max(1, rhu(m.W * 0.2))
        self.a = max(1, self.xc // 2)
        self.w45 = w45(m.s)
        self.ds = rhu(1.5 * m.s)
        self.dx = (m.W - self.ds) // 2

    # --- primitives -----------------------------------------------------
    def rect(self, x0, y0, x1, y1, on=True, clip=False):
        if clip:
            x0, x1 = max(x0, 0), min(x1, self.W)
        for y in range(y0, y1):
            for x in range(x0, x1):
                if on:
                    self.px.add((x, y))
                else:
                    self.px.discard((x, y))

    def v(self, x, y0, y1):
        self.rect(x, y0, x + self.s, y1)

    def h(self, y, x0, x1):
        self.rect(x0, y, x1, y + self.s)

    def band(self, xl, r, w, r1=None):
        """A diagonal's run on row r, tapering to stem width at the box edge."""
        if xl < 0:
            x0, x1 = 0, max(self.s, xl + w)
        elif xl + w > self.W:
            x0, x1 = min(self.W - self.s, xl), self.W
        else:
            x0, x1 = xl, xl + w
        self.rect(x0, r, x1, (r + 1) if r1 is None else r1)

    def corner(self, pt, which, c=None, inner=True):
        """Chamfer the outer corner at point pt; keep the stroke width with an
        inner fill when both strokes of the corner exist."""
        x, y = pt
        cx, cy = c or self.c
        s = self.s
        sx = 1 if which[1] == "l" else -1
        sy = 1 if which[0] == "t" else -1

        def place(ox, oy, i, j):
            px = ox + i if sx > 0 else ox - 1 - i
            py = oy + j if sy > 0 else oy - 1 - j
            return (px, py)

        for i, j in tri(cx, cy):
            self.cuts.add(place(x, y, i, j))
        if inner:
            wd = s if cy >= 2 * cx else w45(s)
            cix = wd + cx * (1 - s / cy) - s
            ciy = cy * (1 + (wd - s) / cx) - s
            for i, j in tri(cix, ciy):
                self.fills.add(place(x + sx * s, y + sy * s, i, j))

    def fit(self, c, w, h):
        cx, cy = c
        ratio = cy // cx if cx else 2
        while cx > 0:
            ey = rhu(cy * (cx - 0.5) / cx)
            if 2 * ey + 1 <= h and 2 * cx + 1 <= w:
                return (cx, cy)
            cx -= 1
            cy = cx * ratio
        return None

    def ring(self, x0, y0, x1, y1, sides="tblr", ch="", c=None, fit=True):
        s = self.s
        if "t" in sides:
            self.h(y0, x0, x1)
        if "b" in sides:
            self.h(y1 - s, x0, x1)
        if "l" in sides:
            self.v(x0, y0, y1)
        if "r" in sides:
            self.v(x1 - s, y0, y1)
        c = c or self.c
        if fit:
            c = self.fit(c, x1 - x0, y1 - y0)
        if not c:
            return
        pts = {"tl": (x0, y0), "tr": (x1, y0), "bl": (x0, y1), "br": (x1, y1)}
        for k in ch.split():
            self.corner(pts[k], k, c)

    def term1(self, length, open_min=None):
        """Terminal length that leaves at least open_min rows of aperture."""
        open_min = max(1, self.s) if open_min is None else open_min
        return min(self.t, max(0, length - open_min))

    def term2(self, length):
        return min(self.t, max(0, (length - max(2, 2 * self.s - 1)) // 2))

    def mirror(self):
        self.px |= {(self.W - 1 - x, y) for (x, y) in self.px}

    def done(self):
        return (self.px | self.fills) - self.cuts


GLYPHS = {}


def glyph(*chars):
    def deco(fn):
        for ch in chars:
            GLYPHS[ch] = fn
        return fn

    return deco


# --- shared shapes ----------------------------------------------------------
def s_shape(g: G, top, bottom):
    s, t, W, xr = g.s, g.t, g.W, g.xr
    mid = top + (bottom - top - s) // 2
    need = t + (2 if top > 0 else 1)
    g.ring(0, top, W, mid + s, "tlb", "tl bl")
    if mid - top - s >= need:
        g.v(xr, top, top + s + t)
        g.corner((W, top), "tr")
    g.ring(0, mid, W, bottom, "trb", "tr br")
    if bottom - s - (mid + s) >= need:
        g.v(0, bottom - s - t, bottom)
        g.corner((0, bottom), "bl")


def v_shape(g: G, top):
    s, B, xc = g.s, g.B, g.xc
    for j in range(xc + 1):
        y1 = B - 2 * j
        y0 = max(y1 - 2, top)
        if y1 > top:
            g.rect(xc - j, y0, xc - j + s, y1)
    if B - 2 * xc > top:
        g.v(0, top, B - 2 * xc)
    g.mirror()


def w_shape(g: G, top):
    s, B, xc = g.s, g.B, g.xc
    g.v(0, top, B)
    for k in range(xc - s + 1):
        g.rect(s + k, max(B - 2 * k - 2, top), 2 * s + k, B - 2 * k)
    g.mirror()


def x_shape(g: G, top, bottom):
    W, w = g.W, g.w45
    H = bottom - top
    for r in range(top, bottom):
        xl = (W - w + 2 * (r - top) + 1 - H) // 2
        g.band(xl, r, w)
    g.mirror()


def z_shape(g: G, top):
    s, W, w, B = g.s, g.W, g.w45, g.B
    H = B - top
    g.h(top, 0, W)
    g.h(B - s, 0, W)
    for r in range(top + s, B - s):
        xl = (W - w - (2 * (r - top) + 1 - H)) // 2
        g.band(xl, r, w)


def kleg(g: G, top, mid, bottom):
    s, w = g.s, g.w45
    g.v(0, min(top, 0) if top == 0 else 0, g.B)
    g.h(mid, s, 2 * s)
    for r in range(mid - 1, top - 1, -1):
        k = mid - 1 - r
        g.band(2 * s + k - (w - s), r, w)
    for r in range(mid + s, bottom):
        k = r - (mid + s)
        g.band(2 * s + k - (w - s), r, w)


def desc_hook(g: G):
    """Right stem running into a descender bar: g, y."""
    g.v(g.xr, g.X, g.D)
    g.h(g.D - g.s, g.s, g.W)
    g.corner((g.W, g.D), "br")


def dot(g: G, x, y, w=None, h=None):
    g.rect(x, y, x + (w or g.s), y + (h or g.s))


def eq_bars(g: G, x0, x1):
    g2 = max(1, g.s)
    g.h(g.MID - g2, x0, x1)
    g.h(g.MID + g2, x0, x1)


# --- uppercase --------------------------------------------------------------
@glyph("A")
def _(g):
    g.ring(0, 0, g.W, g.B, "tlr", "tl tr", g.cb)
    g.h(g.MID + (g.s if g.m.CAP >= 12 else 0), 0, g.W)


@glyph("B")
def _(g):
    g.ring(0, 0, g.W, g.MID + g.s, "tblr", "tr br")
    g.ring(0, g.MID, g.W, g.B, "tblr", "tr br")


@glyph("C")
def _(g):
    g.ring(0, 0, g.W, g.B, "tblr", "tl tr bl br")
    tt = g.term2(g.B - 2 * g.s)
    g.rect(g.xr, g.s + tt, g.W, g.B - g.s - tt, on=False)


@glyph("D")
def _(g):
    g.ring(0, 0, g.W, g.B, "tblr", "tr br", g.cb)


@glyph("E")
def _(g):
    g.v(0, 0, g.B)
    g.h(0, 0, g.W)
    g.h(g.MID, 0, g.W - g.s)
    g.h(g.B - g.s, 0, g.W)


@glyph("F")
def _(g):
    g.v(0, 0, g.B)
    g.h(0, 0, g.W)
    g.h(g.MID, 0, g.W - g.s)


@glyph("G")
def _(g):
    g.ring(0, 0, g.W, g.B, "tblr", "tl tr bl br")
    g.rect(g.xr, g.s + g.term1(g.MID - g.s), g.W, g.MID, on=False)
    g.h(g.MID, g.xc, g.W)


@glyph("H")
def _(g):
    g.v(0, 0, g.B)
    g.v(g.xr, 0, g.B)
    g.h(g.MID, 0, g.W)


@glyph("I")
def _(g):
    g.v(g.xc, 0, g.B)
    g.h(0, g.ins, g.W - g.ins)
    g.h(g.B - g.s, g.ins, g.W - g.ins)


@glyph("J")
def _(g):
    s = g.s
    g.h(0, g.xc, g.W)
    g.v(g.xr, 0, g.B)
    g.h(g.B - s, 0, g.W)
    ey = rhu(g.c[1] * (g.c[0] - 0.5) / g.c[0])
    g.v(0, g.B - s - max(g.t, ey), g.B)
    g.corner((0, g.B), "bl")
    g.corner((g.W, g.B), "br")


@glyph("K")
def _(g):
    kleg(g, 0, g.MID, g.B)


@glyph("L")
def _(g):
    g.v(0, 0, g.B)
    g.h(g.B - g.s, 0, g.W)


@glyph("M")
def _(g):
    s = g.s
    g.v(0, 0, g.B)
    for k in range(g.xc - s + 1):
        g.rect(s + k, 2 * k, 2 * s + k, min(2 * k + 2, g.B))
    g.mirror()


@glyph("N")
def _(g):
    s = g.s
    g.v(0, 0, g.B)
    g.v(g.xr, 0, g.B)
    n = g.xr - s
    y0 = (g.B - 2 * n) // 2
    for k in range(n):
        g.rect(s + k, max(y0 + 2 * k, 0), 2 * s + k, min(y0 + 2 * k + 2, g.B))


@glyph("O")
def _(g):
    g.ring(0, 0, g.W, g.B, "tblr", "tl tr bl br")


@glyph("P")
def _(g):
    g.v(0, 0, g.B)
    g.ring(0, 0, g.W, g.MID + g.s, "tblr", "tr br")


@glyph("Q")
def _(g):
    g.ring(0, 0, g.W, g.B, "tblr", "tl tr bl br")
    for r in range(g.B - g.s, g.D):
        g.band(g.xc + g.s + (r - g.B) - (g.w45 - g.s) // 2, r, g.w45)


@glyph("R")
def _(g):
    s, w = g.s, g.w45
    g.v(0, 0, g.B)
    g.ring(0, 0, g.W, g.MID + s, "tblr", "tr br")
    for r in range(g.MID + s, g.B):
        g.band(max(g.W - w - (g.B - 1 - r), s), r, w)


@glyph("S")
def _(g):
    s_shape(g, 0, g.B)


@glyph("T")
def _(g):
    g.h(0, 0, g.W)
    g.v(g.xc, 0, g.B)


@glyph("U")
def _(g):
    g.ring(0, 0, g.W, g.B, "lbr", "bl br")


@glyph("V")
def _(g):
    v_shape(g, 0)


@glyph("W")
def _(g):
    w_shape(g, 0)


@glyph("X")
def _(g):
    x_shape(g, 0, g.B)


@glyph("Y")
def _(g):
    w = g.w45
    for r in range(g.MID - 1, -1, -1):
        g.band(g.xc - 1 - (g.MID - 1 - r), r, w)
    g.mirror()
    g.v(g.xc, g.MID, g.B)


@glyph("Z")
def _(g):
    z_shape(g, 0)


# --- digits -----------------------------------------------------------------
@glyph("0")
def _(g):
    s, W, w = g.s, g.W, g.w45
    g.ring(0, 0, W, g.B, "tblr", "tl tr bl br")
    for r in range(s, g.B - s):
        xl = (W - w - (2 * r + 1 - g.B)) // 2
        if xl >= s and xl + w <= W - s:
            g.rect(xl, r, xl + w, r + 1)


@glyph("1")
def _(g):
    s = g.s
    g.v(g.xc, 0, g.B)
    for k in range(1, max(1, g.xc // 2) + 1):
        g.rect(g.xc - k, s + k - 1, g.xc - k + s, s + k - 1 + s)
    g.h(g.B - s, g.ins, g.W - g.ins)


@glyph("2")
def _(g):
    s, t, W = g.s, g.t, g.W
    g.h(0, 0, W)
    g.v(g.xr, 0, g.MID + s)
    if g.MID - s >= t + 1:
        g.v(0, 0, s + t)
    g.corner((0, 0), "tl")
    g.corner((W, 0), "tr")
    g.corner((W, g.MID + s), "br")
    g.h(g.MID, 0, W)
    g.corner((0, g.MID), "tl")
    g.v(0, g.MID, g.B)
    g.h(g.B - s, 0, W)


@glyph("3")
def _(g):
    s, t, W = g.s, g.t, g.W
    g.h(0, 0, W)
    g.v(g.xr, 0, g.B)
    g.h(g.B - s, 0, W)
    g.h(g.MID, g.xc, W)
    g.v(0, 0, s + t)
    g.v(0, g.B - s - t, g.B)
    for pt, k in [((0, 0), "tl"), ((W, 0), "tr"), ((0, g.B), "bl"), ((W, g.B), "br")]:
        g.corner(pt, k)
    c = g.fit(g.c, W, g.MID + s) or (1, 2)
    g.corner((W, g.MID + s), "br", c)
    g.corner((W, g.MID), "tr", c)


@glyph("4")
def _(g):
    s, w = g.s, g.w45
    x3 = g.W - 2 * s
    y4 = g.MID + s
    g.v(x3, 0, g.B)
    g.h(y4, 0, g.W)
    for r in range(y4 - 1, -1, -1):
        xl = (y4 - 1 - r) - (w - s)
        if xl + w > x3 + s:
            break
        g.band(xl, r, w)


@glyph("5")
def _(g):
    s, t, W = g.s, g.t, g.W
    y5 = max(g.MID - s, s + 1)
    g.h(0, 0, W)
    g.v(0, 0, y5 + s)
    g.h(y5, 0, W)
    g.v(g.xr, y5, g.B)
    g.h(g.B - s, 0, W)
    g.corner((W, y5), "tr")
    g.corner((W, g.B), "br")
    if g.B - 2 * s - y5 >= t + 1:
        g.v(0, g.B - s - t, g.B)
        g.corner((0, g.B), "bl")


@glyph("6")
def _(g):
    g.ring(0, 0, g.W, g.B, "tblr", "tl tr bl br")
    g.rect(g.xr, g.s, g.W, g.MID, on=False)
    g.h(g.MID, 0, g.W)
    g.corner((g.W, g.MID), "tr", g.fit(g.c, g.W, g.B - g.MID))


@glyph("7")
def _(g):
    s = g.s
    g.h(0, 0, g.W)
    n = g.xr - g.xc + 1
    for k in range(n):
        g.rect(g.xr - k, min(s + 2 * k, g.B), g.xr - k + s, min(s + 2 * k + 2, g.B))
    g.v(g.xc, min(s + 2 * n - 2, g.B), g.B)


@glyph("8")
def _(g):
    g.ring(0, 0, g.W, g.MID + g.s, "tblr", "tl tr bl br")
    g.ring(0, g.MID, g.W, g.B, "tblr", "tl tr bl br")


@glyph("9")
def _(g):
    g.ring(0, 0, g.W, g.B, "tblr", "tl tr bl br")
    g.rect(0, g.MID + g.s, g.s, g.B - g.s, on=False)
    g.h(g.MID, 0, g.W)
    g.corner((0, g.MID + g.s), "bl", g.fit(g.c, g.W, g.MID + g.s))


# --- lowercase --------------------------------------------------------------
@glyph("a")
def _(g):
    g.h(g.X, g.s, g.W)
    g.v(g.xr, g.X, g.B)
    g.corner((g.W, g.X), "tr")
    g.ring(0, g.XM, g.W, g.B, "tlb", "tl bl")


@glyph("b")
def _(g):
    g.v(0, 0, g.B)
    g.ring(0, g.X, g.W, g.B, "tbr", "tr br")


@glyph("c")
def _(g):
    g.ring(0, g.X, g.W, g.B, "tblr", "tl tr bl br")
    tt = g.term2(g.m.XH - 2 * g.s)
    g.rect(g.xr, g.X + g.s + tt, g.W, g.B - g.s - tt, on=False)


@glyph("d")
def _(g):
    g.v(g.xr, 0, g.B)
    g.ring(0, g.X, g.W, g.B, "tbl", "tl bl")


@glyph("e")
def _(g):
    g.ring(0, g.X, g.W, g.B, "tblr", "tl tr bl")
    g.h(g.XM, 0, g.W)
    g.rect(g.xr, g.XM + g.s, g.W, g.B - g.s, on=False)
    g.corner((g.W, g.B), "br", g.fit(g.c, g.W, g.m.XH), inner=False)


@glyph("f")
def _(g):
    g.v(g.xc, 0, g.B)
    g.h(0, g.xc, g.W)
    g.corner((g.xc, 0), "tl", g.cs)
    g.h(g.X, g.xc - g.a, g.xc + g.s + g.a)


@glyph("g")
def _(g):
    g.ring(0, g.X, g.W, g.B, "tlb", "tl bl")
    desc_hook(g)


@glyph("h")
def _(g):
    g.v(0, 0, g.B)
    g.h(g.X, 0, g.W)
    g.v(g.xr, g.X, g.B)
    g.corner((g.W, g.X), "tr")


@glyph("i")
def _(g):
    s = g.s
    g.v(g.xc, g.X, g.B)
    g.h(g.X, g.xc - g.a, g.xc + s)
    g.h(g.B - s, g.ins, g.W - g.ins)
    dot(g, g.xc, g.X - max(1, s) - s)


@glyph("j")
def _(g):
    s = g.s
    xj = g.xc + max(1, s)
    g.v(xj, g.X, g.D)
    g.h(g.X, xj - g.a, xj + s)
    g.h(g.D - s, g.ins, xj + s)
    g.corner((xj + s, g.D), "br")
    dot(g, xj, g.X - max(1, s) - s)


@glyph("k")
def _(g):
    kleg(g, g.X, g.XM, g.B)


@glyph("l")
def _(g):
    g.h(0, g.xc - g.a, g.xc + g.s)
    g.v(g.xc, 0, g.B)
    g.h(g.B - g.s, g.xc, min(g.W, g.xc + g.s + 2 * g.a))


@glyph("m")
def _(g):
    g.v(0, g.X, g.B)
    g.v(g.xc, g.X, g.B)
    g.v(g.xr, g.X, g.B)
    g.h(g.X, 0, g.W)
    g.corner((g.W, g.X), "tr")


@glyph("n")
def _(g):
    g.v(0, g.X, g.B)
    g.h(g.X, 0, g.W)
    g.v(g.xr, g.X, g.B)
    g.corner((g.W, g.X), "tr")


@glyph("o")
def _(g):
    g.ring(0, g.X, g.W, g.B, "tblr", "tl tr bl br")


@glyph("p")
def _(g):
    g.v(0, g.X, g.D)
    g.ring(0, g.X, g.W, g.B, "tbr", "tr br")


@glyph("q")
def _(g):
    g.v(g.xr, g.X, g.D)
    g.ring(0, g.X, g.W, g.B, "tbl", "tl bl")


@glyph("r")
def _(g):
    g.v(0, g.X, g.B)
    g.h(g.X, 0, g.W)
    g.v(g.xr, g.X, g.X + g.s + g.t)
    g.corner((g.W, g.X), "tr")


@glyph("s")
def _(g):
    s_shape(g, g.X, g.B)


@glyph("t")
def _(g):
    s = g.s
    g.v(g.xc, g.X // 2, g.B)
    g.h(g.X, g.xc - g.a, g.xc + s + g.a)
    g.h(g.B - s, g.xc, min(g.W, g.xc + s + 2 * g.a))
    g.corner((g.xc, g.B), "bl", (1, 2) if s == 1 else g.c)


@glyph("u")
def _(g):
    g.v(0, g.X, g.B)
    g.h(g.B - g.s, 0, g.W)
    g.v(g.xr, g.X, g.B)
    g.corner((0, g.B), "bl")


@glyph("v")
def _(g):
    v_shape(g, g.X)


@glyph("w")
def _(g):
    w_shape(g, g.X)


@glyph("x")
def _(g):
    x_shape(g, g.X, g.B)


@glyph("y")
def _(g):
    g.v(0, g.X, g.B)
    g.h(g.B - g.s, 0, g.W)
    g.corner((0, g.B), "bl")
    desc_hook(g)


@glyph("z")
def _(g):
    z_shape(g, g.X)


# --- punctuation ------------------------------------------------------------
@glyph(" ")
def _(g):
    pass


@glyph(".")
def _(g):
    dot(g, g.dx, g.B - g.ds, g.ds, g.ds)


def comma_tail(g):
    s = g.s
    x1 = g.dx + g.ds
    g.rect(x1 - s, g.B, x1, g.B + s)
    g.rect(x1 - 2 * s, g.B + s, x1 - s, g.B + 2 * s)


@glyph(",")
def _(g):
    dot(g, g.dx, g.B - g.ds, g.ds, g.ds)
    comma_tail(g)


@glyph(":")
def _(g):
    dot(g, g.dx, g.B - g.ds, g.ds, g.ds)
    dot(g, g.dx, g.X, g.ds, g.ds)


@glyph(";")
def _(g):
    dot(g, g.dx, g.B - g.ds, g.ds, g.ds)
    dot(g, g.dx, g.X, g.ds, g.ds)
    comma_tail(g)


@glyph("!")
def _(g):
    s = g.s
    g.v(g.xc, 0, g.B - s - max(1, s))
    dot(g, g.xc, g.B - s)


@glyph("?")
def _(g):
    s, t, W = g.s, g.t, g.W
    g.h(0, 0, W)
    g.v(g.xr, 0, g.MID + s)
    g.v(0, 0, s + t)
    g.corner((0, 0), "tl")
    g.corner((W, 0), "tr")
    g.corner((W, g.MID + s), "br")
    g.h(g.MID, g.xc, W)
    g.v(g.xc, g.MID, g.B - s - max(1, s))
    dot(g, g.xc, g.B - s)


@glyph('"')
def _(g):
    q = max(2, rhu(g.m.CAP * 0.3))
    g.v(g.xc - g.s, 0, q)
    g.v(g.xc + g.s, 0, q)


@glyph("'")
def _(g):
    g.v(g.xc, 0, max(2, rhu(g.m.CAP * 0.3)))


@glyph("`")
def _(g):
    for k in range(max(2, rhu(g.m.CAP * 0.3))):
        g.rect(g.xc - 1 + k, k, g.xc - 1 + k + g.s, k + 1)


@glyph("(")
def _(g):
    s = g.s
    xp = g.xc - (s if s > 1 else 1)
    g.ring(xp, -1, xp + 2 * s + (s > 1), g.B + 1, "tlb", "tl bl", (s, 2 * s), fit=False)


@glyph(")")
def _(g):
    GLYPHS["("](g)
    g.px = {(g.W - 1 - x, y) for (x, y) in g.px}
    g.cuts = {(g.W - 1 - x, y) for (x, y) in g.cuts}
    g.fills = {(g.W - 1 - x, y) for (x, y) in g.fills}


@glyph("[")
def _(g):
    s = g.s
    xp = g.xc - (s if s > 1 else 1)
    g.ring(xp, -1, xp + 2 * s + (s > 1), g.B + 1, "tlb")


@glyph("]")
def _(g):
    GLYPHS["["](g)
    g.px = {(g.W - 1 - x, y) for (x, y) in g.px}


@glyph("{")
def _(g):
    s = g.s
    g.ring(g.xc, -1, g.xc + 2 * s + (s > 1), g.B + 1, "tlb")
    g.rect(g.xc, g.MID, g.xc + s, g.MID + s, on=False)
    g.rect(g.xc - s, g.MID, g.xc, g.MID + s)


@glyph("}")
def _(g):
    GLYPHS["{"](g)
    g.px = {(g.W - 1 - x, y) for (x, y) in g.px}


@glyph("/")
def _(g):
    s = g.s
    n = min(g.xr + 1, (g.m.top + g.m.CAP + g.m.DESC) // 2)
    x0 = g.xr - (g.xr + 1 - n) // 2
    y0 = max(-((2 * n - g.m.CAP) // 2), -g.m.top)
    for k in range(n):
        g.rect(x0 - k, y0 + 2 * k, x0 - k + s, y0 + 2 * k + 2)


@glyph("\\")
def _(g):
    GLYPHS["/"](g)
    g.px = {(g.W - 1 - x, y) for (x, y) in g.px}


@glyph("|")
def _(g):
    g.v(g.xc, -1, g.D)


@glyph("_")
def _(g):
    g.h(g.D - g.s, 0, g.W)


@glyph("-")
def _(g):
    g.h(g.MID, g.ins, g.W - g.ins)


@glyph("+")
def _(g):
    g.h(g.MID, 0, g.W)
    g.v(g.xc, g.MID - g.xc, g.MID + g.s + g.xc)


@glyph("=")
def _(g):
    eq_bars(g, 0, g.W)


@glyph("*")
def _(g):
    s, a = g.s, g.xc
    g.v(g.xc, g.MID - a, g.MID + s + a)
    for d in range(1, a + 1):
        for sx in (-1, 1):
            for sy in (-1, 1):
                dot(g, g.xc + sx * d, g.MID + sy * d)


@glyph("#")
def _(g):
    s = g.s
    xa = max(1, (g.W - 3 * s) // 2)
    g.v(xa, 0, g.B)
    g.v(g.W - xa - s, 0, g.B)
    eq_bars(g, 0, g.W)


@glyph("$")
def _(g):
    s_shape(g, g.s, g.B - g.s)
    g.v(g.xc, 0, g.B)


@glyph("%")
def _(g):
    s = g.s
    dd = max(2, rhu(g.W * 0.4))
    for r in range(g.B):
        t = 2 * r + 1 - g.B
        step = (abs(t) + 2) // 4
        g.rect(g.xc - (step if t > 0 else -step), r, g.xc - (step if t > 0 else -step) + s, r + 1)
    g.rect(0, 0, dd, dd)
    g.rect(g.W - dd, g.B - dd, g.W, g.B)


@glyph("&")
def _(g):
    s, w = g.s, g.w45
    g.ring(0, 0, g.W - s, g.MID + s, "tblr", "tl tr bl br")
    g.v(0, g.MID + s, g.B)
    g.h(g.B - s, 0, g.xc + s)
    g.corner((0, g.B), "bl", (1, 2))
    for r in range(g.MID + s, g.B):
        g.band(g.W - w - (g.B - 1 - r), r, w)
    g.rect(g.xr, g.MID + s, g.W, g.MID + 2 * s)


@glyph("~")
def _(g):
    s = g.s
    ya = g.MID - (s + 1) // 2
    g.h(ya, s, g.xc + s)
    g.rect(g.xr, ya, g.W, ya + s)
    g.rect(0, ya + s, s, ya + 2 * s)
    g.h(ya + s, g.xc, g.xr)


@glyph("^")
def _(g):
    for k in range(g.xc + 1):
        g.rect(g.xc - k, k, g.xc - k + g.s, k + 1)
    g.mirror()


@glyph("<")
def _(g):
    s = g.s
    x0 = -(g.W % 2)
    for k in range((g.W + 1) // 2):
        xa = x0 + 2 * k
        g.rect(max(xa, 0), g.MID - k, xa + 2, g.MID - k + s)
        g.rect(max(xa, 0), g.MID + k, xa + 2, g.MID + k + s)


@glyph(">")
def _(g):
    GLYPHS["<"](g)
    g.px = {(g.W - 1 - x, y) for (x, y) in g.px}


@glyph("@")
def _(g):
    s = g.s
    g.ring(0, 0, g.W, g.B, "tblr", "tl tr bl br")
    g.rect(g.xr, g.B - 2 * s, g.W, g.B - s, on=False)
    g.ring(2 * s, 2 * s, g.W, g.B - 2 * s, "tblr")


# --- UI symbols -------------------------------------------------------------
@glyph("→")
def _(g):
    g.h(g.MID, 0, g.W)
    for k in range(1, g.xc + 1):
        dot(g, g.xr - k, g.MID - k)
        dot(g, g.xr - k, g.MID + k)


@glyph("←")
def _(g):
    GLYPHS["→"](g)
    g.px = {(g.W - 1 - x, y) for (x, y) in g.px}


@glyph("↑")
def _(g):
    g.v(g.xc, 0, g.B)
    for k in range(1, g.xc + 1):
        dot(g, g.xc - k, k)
        dot(g, g.xc + k, k)


@glyph("↓")
def _(g):
    g.v(g.xc, 0, g.B)
    for k in range(1, g.xc + 1):
        dot(g, g.xc - k, g.B - g.s - k)
        dot(g, g.xc + k, g.B - g.s - k)


@glyph("▸")
def _(g):
    half = (g.W - 1) // 2
    cy = g.MID + g.s // 2
    for d in range(-half, half + 1):
        g.rect(0, cy + d, g.W - 2 * abs(d), cy + d + 1)


@glyph("▾")
def _(g):
    y0 = g.XM - g.xc // 2
    for k in range(g.xc + 1 + (g.s - 1)):
        g.rect(min(k, g.W // 2), y0 + k, max(g.W - k, g.W // 2), y0 + k + 1)


@glyph("✓")
def _(g):
    s = g.s
    bx, by = g.a, g.B - s
    for k in range(0, g.W - bx):
        dot(g, bx + k, by - k, s, s)
    for k in range(1, g.a + 1):
        dot(g, bx - k, by - k, s, s)


@glyph("×")
def _(g):
    x_shape(g, g.MID - g.xc, g.MID - g.xc + g.W)


@glyph("•")
def _(g):
    d = g.ds + (1 if (g.W - g.ds) % 2 else 0)
    x = (g.W - d) // 2
    g.rect(x, g.MID - d // 2 + g.s // 2, x + d, g.MID - d // 2 + g.s // 2 + d)


@glyph("…")
def _(g):
    for x in (0, g.xc, g.xr):
        dot(g, x, g.B - g.s)


@glyph("°")
def _(g):
    s = g.s
    g.ring(g.xc - s, 0, g.xc + 2 * s, 3 * s, "tblr")


ASCII = "".join(chr(c) for c in range(32, 127))
SYMBOLS = "←→↑↓▸▾✓×•…°"
CHARSET = ASCII + SYMBOLS


def build(m: Master) -> dict[str, frozenset]:
    font = {}
    for ch in CHARSET:
        g = G(m)
        GLYPHS[ch](g)
        font[ch] = frozenset(g.done())
    return font


def rows(m: Master, pixels) -> list[str]:
    """Glyph as text rows covering the whole cell."""
    return [
        "".join("#" if (x, y) in pixels else "." for x in range(m.W))
        for y in range(-m.top, m.CAP + m.DESC + m.lead)
    ]


def strike_file_name(m: Master) -> str:
    return f"irreden_mono_{m.adv}x{m.line}{'b' if m.name.endswith('b') else ''}.bdf"


def write_bdf(m: Master, path) -> None:
    """One strike as BDF 2.1, every glyph in the full advance x line cell."""
    font = build(m)
    ascent, descent = m.top + m.CAP, m.DESC + m.lead
    width_bytes = (m.adv + 7) // 8
    out = [
        "STARTFONT 2.1",
        "FONT -Irreden-Irreden Mono-Medium-R-Normal-"
        f"-{m.line}-{m.line * 10}-75-75-C-{m.adv * 10}-ISO10646-1",
        f"SIZE {m.line} 75 75",
        f"FONTBOUNDINGBOX {m.adv} {m.line} 0 {-descent}",
        "STARTPROPERTIES 8",
        'FAMILY_NAME "Irreden Mono"',
        f"PIXEL_SIZE {m.line}",
        f"FONT_ASCENT {ascent}",
        f"FONT_DESCENT {descent}",
        f"CAP_HEIGHT {m.CAP}",
        f"X_HEIGHT {m.XH}",
        'SPACING "C"',
        "DEFAULT_CHAR 63",
        "ENDPROPERTIES",
        f"CHARS {len(CHARSET)}",
    ]
    for ch in CHARSET:
        pixels = font[ch]
        for x, y in pixels:
            if not (0 <= x < m.adv and -m.top <= y < m.CAP + descent):
                raise ValueError(f"master {m.name}: {ch!r} leaves its cell at {(x, y)}")
        out += [
            f"STARTCHAR U+{ord(ch):04X}",
            f"ENCODING {ord(ch)}",
            f"SWIDTH {round(1000 * m.adv / m.line)} 0",
            f"DWIDTH {m.adv} 0",
            f"BBX {m.adv} {m.line} 0 {-descent}",
            "BITMAP",
        ]
        for y in range(-m.top, m.CAP + descent):
            bits = 0
            for x in range(m.adv):
                if (x, y) in pixels:
                    bits |= 1 << (width_bytes * 8 - 1 - x)
            out.append(f"{bits:0{width_bytes * 2}X}")
        out.append("ENDCHAR")
    out.append("ENDFONT")
    with open(path, "w", encoding="ascii") as handle:
        handle.write("\n".join(out) + "\n")


def read_bdf(path) -> tuple[dict[str, int], dict[str, frozenset]]:
    """Parse a strike written in the full-cell form write_bdf produces.

    Returns the font properties and, per character, the lit pixels in the
    generator's coordinates (y = 0 at the cap line).
    """
    with open(path, encoding="ascii") as handle:
        lines = handle.read().split("\n")
    props: dict[str, int] = {}
    for line in lines:
        key, _, value = line.partition(" ")
        if key in ("FONT_ASCENT", "FONT_DESCENT", "CAP_HEIGHT", "X_HEIGHT", "PIXEL_SIZE"):
            props[key] = int(value)
        if key == "FONTBOUNDINGBOX":
            props["ADVANCE"] = int(value.split()[0])
    top = props["FONT_ASCENT"] - props["CAP_HEIGHT"]
    glyphs: dict[str, frozenset] = {}
    for i, line in enumerate(lines):
        if not line.startswith("ENCODING"):
            continue
        start = lines.index("BITMAP", i) + 1
        pixels = set()
        for row in range(props["PIXEL_SIZE"]):
            text = lines[start + row]
            value, bits = int(text, 16), len(text) * 4
            for x in range(props["ADVANCE"]):
                if value >> (bits - 1 - x) & 1:
                    pixels.add((x, row - top))
        glyphs[chr(int(line.split()[1]))] = frozenset(pixels)
    return props, glyphs


SYMMETRIC = 'AHIMOTUVWXY8ovwx+=^|!*"'
# Pairs whose separation scales with the stem: at least 3 pixels per stem unit.
CORE_PAIRS = ("O0", "Il", "l1", "I1", "5S")
# Pairs that differ by a corner or an ascender in every small pixel font.
OTHER_PAIRS = ("8B", "DO", "ce", "nh", "G6", "rn", "38", "68", "98", ".,", ":;", "CG")


def check_font(m: Master, font: dict[str, frozenset]) -> list[str]:
    """The structural rules a strike must satisfy; returns one line per finding."""
    findings = []
    if set(font) != set(CHARSET):
        findings.append(f"character set differs by {sorted(set(font) ^ set(CHARSET))}")
    seen: dict[frozenset, str] = {}
    for ch, pixels in font.items():
        if not pixels and ch != " ":
            findings.append(f"{ch!r} is blank")
        if pixels and pixels in seen:
            findings.append(f"{ch!r} repeats {seen[pixels]!r}")
        seen.setdefault(pixels, ch)
        for x, y in pixels:
            if not (0 <= x < m.adv and -m.top <= y < m.CAP + m.DESC + m.lead):
                findings.append(f"{ch!r} leaves its cell at {(x, y)}")
                break
    for ch in SYMMETRIC:
        pixels = font.get(ch, frozenset())
        if pixels != {(m.W - 1 - x, y) for x, y in pixels}:
            findings.append(f"{ch!r} is not mirror-symmetric")
    for pairs, floor in ((CORE_PAIRS, 3 * m.s), (OTHER_PAIRS, 2)):
        for a, b in pairs:
            distance = len(font.get(a, frozenset()) ^ font.get(b, frozenset()))
            if distance < floor:
                findings.append(f"{a!r} and {b!r} differ by {distance} px, under {floor}")
    return findings


def write_manifest(directory) -> None:
    import json

    strikes = [
        {
            "file": strike_file_name(m),
            "pixel_size": m.line,
            "weight": "bold" if m.name.endswith("b") else "regular",
        }
        for m in MASTERS.values()
    ]
    manifest = {"version": 1, "family": "Irreden Mono", "strikes": strikes, "fallback": []}
    with open(directory / MANIFEST_NAME, "w", encoding="ascii") as handle:
        handle.write(json.dumps(manifest, indent=2) + "\n")


def diff_against(directory) -> list[str]:
    """Glyphs whose committed bitmap differs from what the generator draws."""
    lines = []
    for m in MASTERS.values():
        path = directory / strike_file_name(m)
        if not path.exists():
            lines.append(f"{path.name}: missing")
            continue
        _, committed = read_bdf(path)
        generated = build(m)
        for ch in sorted(set(committed) | set(generated)):
            if committed.get(ch) != generated.get(ch):
                lines.append(f"{path.name}: {ch!r} differs")
    return lines


MANIFEST_NAME = "irreden_mono.irfont"


def main() -> int:
    import argparse
    from pathlib import Path

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--master", default="8", choices=sorted(MASTERS))
    parser.add_argument("--chars", help="print these glyphs as text rows")
    parser.add_argument(
        "--bdf", type=Path, help="write every strike and the family manifest into this directory"
    )
    parser.add_argument(
        "--diff",
        type=Path,
        help="list the glyphs in this directory's strikes that differ from the generator",
    )
    args = parser.parse_args()
    if args.diff:
        print("\n".join(diff_against(args.diff)) or "no differences")
        return 0
    if args.bdf:
        args.bdf.mkdir(parents=True, exist_ok=True)
        for m in MASTERS.values():
            target = args.bdf / strike_file_name(m)
            write_bdf(m, target)
            print(target)
        write_manifest(args.bdf)
        return 0
    m = MASTERS[args.master]
    font = build(m)
    for ch in args.chars or CHARSET:
        print(repr(ch))
        print("\n".join(rows(m, font[ch])))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
