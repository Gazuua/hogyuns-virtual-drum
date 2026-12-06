"""앱 아이콘의 SVG를 만든다. 사용자가 고른 '불타는 헤드'(2026-12-06, d3b를 다듬은 것):
빨간 테의 킥 헤드, 가운데 노란 번개, 테 위로 불꽃 세 갈래, 뒤로 엇갈린 흰 스틱.

    python -I tools/icon_art.py       # assets/icon*.svg를 다시 쓰고 src/app/AppMark.cpp의 path를 맞춘다
    python -I tools/make_icon.py      # 그 SVG로 assets/icon.ico, icon.png

그림과 쓰는 크기:
    icon.svg            40px부터. 스틱까지 다 그린다.
    icon-small.svg      32px. 스틱을 빼고 테·불꽃·번개를 키운다. 32 격자에 맞춘다.
    icon-24/20/16.svg   그 크기 격자에 맞춘 것. 테는 반지름이 정수라 위아래 좌우 끝이 화소에 맞고,
                        불꽃과 번개는 칸으로 그린다(아래 GRID_ART).
    icon-mark.svg       앱 윗줄 마크. 24 격자, 바탕 없이 path 셋(불꽃, 테, 번개). 헤드는 비워 윗줄 바탕이 보인다.

색은 무대 2 토큰만 쓴다. path는 M, L, C, Z만 써서 JUCE의 parseSVGPath로 그대로 읽힌다.
채움은 시계 방향, 구멍은 반시계 방향이다(nonzero, evenodd 어느 쪽으로 칠해도 같다).
"""
import math
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
ASSETS = ROOT / "assets"
MARK_CPP = ROOT / "src" / "app" / "AppMark.cpp"
CANVAS = 1024

# 무대 2 토큰
VOID = "#0C0C0E"     # 테두리, 틈, 헤드
FLAME = "#FF8C1A"    # 불꽃
EMBER = "#FF4B3A"    # 테
SPARK = "#FFD43B"    # 번개
ON = "#F1EFEA"       # 스틱


# ---------------------------------------------------------------- 그리기 도우미
def num(v):
    s = "%.1f" % v
    if s == "-0.0":
        s = "0"
    return s[:-2] if s.endswith(".0") else s


def area(points):
    """화면 좌표(y 아래)에서 시계 방향이면 양수."""
    n = len(points)
    return sum(points[i][0] * points[(i + 1) % n][1] - points[(i + 1) % n][0] * points[i][1] for i in range(n)) / 2


def poly(points, hole=False):
    if (area(points) > 0) == hole:
        points = list(reversed(points))
    return "M" + "L".join("%s %s" % (num(x), num(y)) for x, y in points) + "Z"


def ellipse(cx, cy, rx, ry, deg=0.0, hole=False):
    """3차 곡선 넷으로 그린 타원. deg만큼 돌린다."""
    k = 0.5523
    local = [(rx, 0), (rx, ry * k), (rx * k, ry), (0, ry), (-rx * k, ry), (-rx, ry * k), (-rx, 0),
             (-rx, -ry * k), (-rx * k, -ry), (0, -ry), (rx * k, -ry), (rx, -ry * k), (rx, 0)]
    if hole:
        local = [(x, -y) for x, y in local]
    t = math.radians(deg)
    c, s = math.cos(t), math.sin(t)
    pts = [(cx + x * c - y * s, cy + x * s + y * c) for x, y in local]
    d = "M%s %s" % (num(pts[0][0]), num(pts[0][1]))
    for i in range(1, len(pts), 3):
        d += "C" + " ".join("%s %s" % (num(x), num(y)) for x, y in pts[i:i + 3])
    return d + "Z"


def circle(cx, cy, r, hole=False):
    return ellipse(cx, cy, r, r, 0, hole)


def arc_points(cx, cy, r, a0, a1, n):
    """각도는 화면 기준(0 = 오른쪽, 90 = 아래). a0에서 a1까지 n 토막."""
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)), cy + r * math.sin(math.radians(a0 + (a1 - a0) * i / n)))
            for i in range(n + 1)]


def cells_outline(rows, unit):
    """칸 모음의 바깥선(칸 사이 이음매 없이). rows는 {줄: [칸, ...]}, 절대 칸 좌표. 시계 방향."""
    filled = {(c, r) for r, cols in rows.items() for c in cols}
    edges = {}
    for c, r in filled:
        for (a, b), nb in ((((c, r), (c + 1, r)), (c, r - 1)), (((c + 1, r), (c + 1, r + 1)), (c + 1, r)),
                           (((c + 1, r + 1), (c, r + 1)), (c, r + 1)), (((c, r + 1), (c, r)), (c - 1, r))):
            if nb not in filled:
                edges.setdefault(a, []).append(b)
    d = ""
    while edges:
        start = min(edges)
        loop, cur = [start], start
        while True:
            nxt = edges[cur].pop()
            if not edges[cur]:
                del edges[cur]
            if nxt == start:
                break
            loop.append(nxt)
            cur = nxt
        n = len(loop)
        corners = [p for i, p in enumerate(loop)
                   if (p[0] - loop[i - 1][0]) * (loop[(i + 1) % n][1] - p[1]) != (p[1] - loop[i - 1][1]) * (loop[(i + 1) % n][0] - p[0])]
        d += "M" + "L".join("%s %s" % (num(x * unit), num(y * unit)) for x, y in corners) + "Z"
    return d


def grown(rows, by=1):
    """칸 모음을 사방(대각 포함)으로 by칸 넓힌 것. 칸으로 그린 것의 테두리."""
    filled = {(c, r) for r, cols in rows.items() for c in cols}
    out = {}
    for c, r in filled:
        for dc in range(-by, by + 1):
            for dr in range(-by, by + 1):
                out.setdefault(r + dr, set()).add(c + dc)
    return {r: sorted(cols) for r, cols in out.items()}


def svg(body, view=CANVAS):
    return '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d">%s</svg>\n' % (view, view, body)


def path(d, fill):
    return '<path d="%s" fill="%s"/>' % (d, fill)


def keyline(d, width, colour=VOID):
    return '<path d="%s" fill="%s" stroke="%s" stroke-width="%s" stroke-linejoin="round"/>' % (d, colour, colour, num(width))


# ---------------------------------------------------------------- 모양
# 불꽃: 테 바깥 원(반지름 1 + 틈) 위에 얹힌 한 덩어리. 단위는 테 반지름, 가운데 (0, 0), y는 아래가 +.
# 갈래 셋: 가운데가 가장 높고 조금 오른쪽으로 기운다. 골 둘(("valley", x))은 밑변 호 위에 놓여 갈래를 가른다.
# 마지막 끝점 None은 밑변 호의 오른쪽 끝.
FLAME_D3B = [
    ((-1.10, -0.80), (-0.90, -1.06), (-0.60, -1.34)),     # 왼쪽 밑 → 왼 갈래 끝
    ((-0.58, -1.18), (-0.48, -1.08), ("valley", -0.34)),  # → 왼 골
    ((-0.34, -1.36), (-0.18, -1.62), (0.06, -1.80)),      # → 가운데 끝
    ((0.06, -1.56), (0.18, -1.22), ("valley", 0.34)),     # → 오른 골
    ((0.46, -1.08), (0.56, -1.18), (0.64, -1.34)),        # → 오른 갈래 끝
    ((0.92, -1.04), (1.10, -0.78), None),                 # → 오른쪽 밑
]

# 작은 그림(32px, 마크)의 불꽃: 같은 꼴에서 양옆 갈래를 어깨에 세우고 굵게 해 작은 크기에서 점으로 흩어지지 않게 했다.
# 24 격자의 칸 불꽃(GRID_ART[24])을 곡선으로 옮긴 것.
FLAME_SMALL = [
    ((-1.12, -0.80), (-0.86, -1.28), (-0.58, -1.50)),
    ((-0.54, -1.30), (-0.50, -1.14), ("valley", -0.42)),
    ((-0.28, -1.36), (-0.12, -1.66), (0.06, -1.86)),
    ((0.10, -1.62), (0.26, -1.34), ("valley", 0.42)),
    ((0.50, -1.14), (0.54, -1.30), (0.58, -1.50)),
    ((0.86, -1.28), (1.12, -0.80), None),
]
SMALL_FLAME_FROM = 214     # 밑변 호가 시작하는 각(도)


def flame(cx, cy, R, gap, curve=FLAME_D3B, sx=1.0, sy=1.0, a0=None):
    """불꽃 path. 밑변은 테에서 gap만큼 띄운 호이고, 골은 그 호 위에 놓인다."""
    Rg = R + gap
    if a0 is None:
        a0 = 180 + math.degrees(math.acos(min(0.99, 0.996 * sx)))
    a1 = 540 - a0

    def P(x, y):
        return (cx + x * R * sx, cy + y * R * sy)

    def on_base(x):
        X = x * R * sx
        return (cx + X, cy - math.sqrt(Rg * Rg - X * X))

    start = (cx + Rg * math.cos(math.radians(a0)), cy + Rg * math.sin(math.radians(a0)))
    end = (cx + Rg * math.cos(math.radians(a1)), cy + Rg * math.sin(math.radians(a1)))
    d = "M%s %s" % (num(start[0]), num(start[1]))
    for c1, c2, e in curve:
        e = end if e is None else on_base(e[1]) if e[0] == "valley" else P(*e)
        d += "C" + " ".join("%s %s" % (num(x), num(y)) for x, y in (P(*c1), P(*c2), e))
    for x, y in arc_points(cx, cy, Rg, a1, a0, 32)[1:-1]:
        d += "L%s %s" % (num(x), num(y))
    return d + "Z"


def ring(cx, cy, R, r):
    return circle(cx, cy, R) + circle(cx, cy, r, hole=True)


# 번개: 가운데 (0, 0), 높이 -1..1. 윗날과 아랫날의 바깥 기울기를 맞춘다.
BOLT = [(-0.06, -1.0), (0.46, -1.0), (0.16, -0.12), (0.52, -0.12), (-0.34, 1.0), (-0.06, 0.10), (-0.44, 0.10)]
# 작은 그림용: 획이 굵다.
BOLT_FAT = [(-0.12, -1.0), (0.54, -1.0), (0.26, -0.16), (0.62, -0.16), (-0.36, 1.0), (-0.14, 0.18), (-0.56, 0.18)]


def bolt(cx, cy, w, h, shape=BOLT, snap=None):
    """번개 path. 상자 가운데가 (cx, cy)가 되게 놓는다. snap을 주면 꼭짓점을 그 간격의 격자에 맞춘다."""
    xs = [x for x, _ in shape]
    ox = (min(xs) + max(xs)) / 2
    pts = [(cx + (x - ox) * w, cy + y * h) for x, y in shape]
    if snap:
        pts = [(round(x / snap) * snap, round(y / snap) * snap) for x, y in pts]
    return poly(pts)


def stick(butt, tip, wb, ws, wn, lb, wt):
    """드럼 스틱: 둥근 꼬리(반폭 wb), 조금 가늘어지는 몸(ws까지), 어깨에서 목(wn)으로 가늘어지고, 끝에 올리브 팁(길이 lb, 반폭 wt)."""
    (x0, y0), (x1, y1) = butt, tip
    L = math.hypot(x1 - x0, y1 - y0)
    ux, uy = (x1 - x0) / L, (y1 - y0) / L

    def at(u, v):
        return (x0 + ux * u - uy * v, y0 + uy * u + ux * v)

    neck = L - 0.8 * lb
    side = [(0, wb), (0.62 * L, ws), (neck, wn)]
    body = [at(u, v) for u, v in side] + [at(u, -v) for u, v in reversed(side)]
    body += [at(wb * math.cos(math.radians(-90 - 180 * i / 12)), wb * math.sin(math.radians(-90 - 180 * i / 12)))
             for i in range(1, 12)]
    bx, by = at(L - lb / 2, 0)
    return poly(body) + ellipse(bx, by, lb / 2, wt, math.degrees(math.atan2(uy, ux)))


def crossed(cx, cy, deg, tip_len, butt_len):
    """(cx, cy)에서 엇갈리는 스틱 둘의 (꼬리, 팁). deg는 세로에서 벌어진 각. 팁이 위로."""
    t = math.radians(deg)
    return [((cx - s * butt_len * math.sin(t), cy + butt_len * math.cos(t)), (cx + s * tip_len * math.sin(t), cy - tip_len * math.cos(t)))
            for s in (1, -1)]


# ---------------------------------------------------------------- 큰 그림 (40px부터)
# 테 반지름 R을 1로 둔 비율. d3b 그대로이고, 다듬은 것은:
#   테는 한 색(위아래로 가른 두 톤을 뺐다), 헤드는 void,
#   스틱은 숟가락 끝 대신 가늘어지는 어깨와 올리브 팁, 꼬리는 조금 짧게(테 밖으로 덜 나온다),
#   검은 테두리와 불꽃·테 사이 틈을 같은 굵기로, 불꽃의 골을 밑변 호 위에 놓아 갈래가 깨끗이 갈리게,
#   전체를 캔버스 가운데에 같은 여백으로.
BIG = dict(ri=0.767, line=0.05, flame=(0.76, 1.0), stick_deg=53, tip=1.62, butt=1.17,
           stick_w=(0.096, 0.082, 0.046, 0.21, 0.066), bolt=(0.63, 0.623), pad=24)


def big_svg():
    p = BIG
    top = 1.80 * p["flame"][1] + p["line"]          # 가운데 불꽃 끝 + 테두리
    bottom = 1 + p["line"]
    R = (CANVAS - 2 * p["pad"]) / (top + bottom)
    cx, cy = CANVAS / 2, p["pad"] + top * R
    K = p["line"] * R
    wb, ws, wn, lb, wt = (v * R for v in p["stick_w"])
    sticks = [stick(b, t, wb, ws, wn, lb, wt) for b, t in crossed(cx, cy, p["stick_deg"], p["tip"] * R, p["butt"] * R)]
    fl = flame(cx, cy, R, K, FLAME_D3B, *p["flame"])
    bw, bh = (v * R for v in p["bolt"])
    out = [keyline("".join(sticks), 2 * K)]
    out += [path(s, ON) for s in sticks]
    out.append(keyline(fl + circle(cx, cy, R), 2 * K))     # 스틱이 테와 불꽃 뒤로 들어간다
    out.append(path(fl, FLAME))
    out.append(path(ring(cx, cy, R, p["ri"] * R), EMBER))
    out.append(path(bolt(cx, cy + 0.012 * R, bw, bh), SPARK))
    return svg("".join(out))


# ---------------------------------------------------------------- 작은 그림 (32, 24, 20, 16px)
# 크기마다 그 격자에 맞춘다. 스틱은 뺀다.
# 테: 가운데와 반지름이 정수라 위아래 좌우 끝이 화소 경계에 놓인다. 곡선으로 그린다.
# 번개와 (24px 이하) 불꽃은 칸으로 그린다. 칸 그림에서 읽는 것은 F(불꽃)와 B(번개)뿐이고,
# o(테), h(헤드), g(틈)는 보기 좋으라고 그려 둔 것이다.
# 불꽃은 테에서 한 칸 넘게 띄우고, 가운데 갈래는 오른쪽으로 조금 기울이고, 양옆 갈래는 어깨에 세운다.
# 32px은 불꽃이 곡선이다(FLAME_SMALL, 위로 조금 눌러 테두리까지 캔버스에 든다).
GRID = {
    32: dict(cx=16, cy=20, R=11, ri=8, flame_sy=0.92),
    24: dict(cx=12, cy=15, R=8, ri=6),
    20: dict(cx=10, cy=12, R=7, ri=5),
    16: dict(cx=8, cy=10, R=6, ri=4),
}

GRID_ART = {
    32: """
................................
................................
................................
................................
................................
................................
................................
................................
...........gggggggggg...........
.........ggggoooooogggg.........
........ggoooooooooooogg........
.......ggoooooooooooooogg.......
......ggooooohhhhhhooooogg......
.....ggoooohhhhhhhhhhoooogg.....
.....goooohhhhhBBBBhhhoooog.....
....ggooohhhhhhBBBBhhhhooogg....
....ggooohhhhhBBBBhhhhhooogg....
....gooohhhhhhBBBBhhhhhhooog....
....gooohhhhhBBBBhhhhhhhooog....
....gooohhhhBBBBBBBBhhhhooog....
....gooohhhhhhhBBBBhhhhhooog....
....gooohhhhhhhBBBhhhhhhooog....
....gooohhhhhhBBBhhhhhhhooog....
....ggooohhhhhBBhhhhhhhooogg....
....ggooohhhhBBhhhhhhhhooogg....
.....goooohhhBhhhhhhhhoooog.....
.....ggoooohhhhhhhhhhoooogg.....
......ggooooohhhhhhooooogg......
.......ggoooooooooooooogg.......
........ggoooooooooooogg........
.........ggggoooooogggg.........
...........gggggggggg...........
""",
    24: """
............F...........
............FF..........
...........FFF..........
.......F...FFFF.F.......
......FF..FFFFF.FF......
.....FFF..FFFFF.FFF.....
....FFFFggggggggFFFF....
....FFgggoooooogggFF....
.....ggoooooooooogg.....
....ggoooohhhhoooogg....
....gooohhhBBBhhooog....
...ggoohhhhBBBhhhoogg...
...gooohhhBBBhhhhooog...
...goohhhhBBBhhhhhoog...
...goohhhBBBBBBhhhoog...
...goohhhhhBBBhhhhoog...
...goohhhhhBBhhhhhoog...
...gooohhhBBhhhhhooog...
...ggoohhhBBhhhhhoogg...
....gooohhBhhhhhooog....
....ggoooohhhhoooogg....
.....ggoooooooooogg.....
......gggooooooggg......
........gggggggg........
""",
    20: """
..........F.........
..........FF........
.....F...FFF..F.....
....FFF.FFFF.FFF....
....FFggggggggFF....
...FFggooooooggFF...
....ggoooooooogg....
...ggooohhhhooogg...
..ggoohhhBBBhhoogg..
..gooohhhBBBhhooog..
..goohhhBBBhhhhoog..
..goohhBBBBBBhhoog..
..goohhhhBBBhhhoog..
..goohhhhBBhhhhoog..
..gooohhBBhhhhooog..
..ggoohhBhhhhhoogg..
...ggooohhhhooogg...
....ggoooooooogg....
.....ggoooooogg.....
......gggggggg......
""",
    16: """
........F.......
.......FF.......
...F..FFFF..F...
..FFggggggggFF..
.FFgggoooogggFF.
..ggoooooooogg..
.ggooohhhhooogg.
.ggoohhhBBhoogg.
.goohhhBBhhhoog.
.goohhBBBBhhoog.
.goohhhhBBhhoog.
.goohhhBBhhhoog.
.ggoohhBhhhoogg.
.ggooohhhhooogg.
..ggoooooooogg..
...gggooooggg...
""",
}


def grid_cells(n):
    """칸 그림에서 (불꽃 칸, 번개 칸)을 읽고, 불꽃이 테에서 떨어져 있고 번개가 헤드 안에 있는지 본다."""
    g = GRID[n]
    lines = GRID_ART[n].strip("\n").split("\n")
    assert len(lines) == n and all(len(line) == n for line in lines), f"{n}px 칸 그림의 크기가 다르다"
    found = {"F": {}, "B": {}}
    for r, line in enumerate(lines):
        for c, ch in enumerate(line):
            if ch in found:
                found[ch].setdefault(r, []).append(c)
                d = math.hypot(c + 0.5 - g["cx"], r + 0.5 - g["cy"])
                ok = d >= g["R"] + 1.5 if ch == "F" else d <= g["ri"] - 0.5
                assert ok, f"{n}px 칸 그림의 {r}줄 {c}칸: {'불꽃이 테에 너무 가깝다' if ch == 'F' else '번개가 헤드 밖이다'}"
    return found["F"], found["B"]


def grid_svg(n):
    g = GRID[n]
    u = CANVAS / n
    cx, cy, R = g["cx"] * u, g["cy"] * u, g["R"] * u
    flame_cells, bolt_cells = grid_cells(n)
    if flame_cells:
        fl = cells_outline(flame_cells, u)
        back = path(circle(cx, cy, R + u) + cells_outline(grown(flame_cells), u), VOID)
    else:
        fl = flame(cx, cy, R, u, FLAME_SMALL, sy=g["flame_sy"], a0=SMALL_FLAME_FROM)
        back = keyline(fl + circle(cx, cy, R), 2 * u)
    out = [back,
           path(fl, FLAME),
           path(ring(cx, cy, R, g["ri"] * u), EMBER),
           path(cells_outline(bolt_cells, u), SPARK)]
    return svg("".join(out))


# ---------------------------------------------------------------- 윗줄 마크 (24 격자)
# 24px 그림과 같은 자리(테 가운데 (12, 15), 반지름 8, 안쪽 6)에 불꽃과 번개를 곡선으로. 테두리는 없다.
# SVG에는 불꽃·테·번개 셋만 넣는다(헤드는 비워 윗줄 바탕이 보인다). 헤드 path는 AppMark.cpp에만 적는다
# (밝은 바탕에서 헤드를 칠할 때 쓴다).
MARK = dict(n=24, cx=12, cy=15, R=8, ri=6, gap=1.0, bolt=(4.0, 4.8))


def mark_paths():
    p = MARK
    cx, cy, R = p["cx"], p["cy"], p["R"]
    return {"flame": flame(cx, cy, R, p["gap"], FLAME_SMALL, a0=SMALL_FLAME_FROM),
            "ring": ring(cx, cy, R, p["ri"]),
            "bolt": bolt(cx, cy, p["bolt"][0], p["bolt"][1], BOLT_FAT, snap=0.5),
            "head": circle(cx, cy, p["ri"])}


def mark_svg():
    m = mark_paths()
    return svg(path(m["flame"], FLAME) + path(m["ring"], EMBER) + path(m["bolt"], SPARK), view=MARK["n"])


def sync_mark_cpp():
    """AppMark.cpp의 path 문자열을 mark_paths()에 맞춘다. 표시(// icon_art.py: <이름>) 다음 줄의 문자열만 바꾼다."""
    if not MARK_CPP.exists():
        return
    text = MARK_CPP.read_text(encoding="utf-8")
    new = text
    for name, d in mark_paths().items():
        new, count = re.subn(r'(// icon_art\.py: %s\n[^"\n]*)"[^"]*"' % name, lambda m: m.group(1) + '"%s"' % d, new)
        if count != 1:
            sys.exit(f"{MARK_CPP.name}에서 '// icon_art.py: {name}' 다음 줄의 문자열을 찾지 못했다")
    if new != text:
        MARK_CPP.write_bytes(new.encode("utf-8"))
        print(f"{MARK_CPP.relative_to(ROOT)} (path 맞춤)")


def main():
    out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else ASSETS
    out.mkdir(parents=True, exist_ok=True)
    files = {"icon.svg": big_svg(), "icon-small.svg": grid_svg(32), "icon-mark.svg": mark_svg()}
    files.update({f"icon-{n}.svg": grid_svg(n) for n in GRID if n != 32})
    for name, text in files.items():
        (out / name).write_bytes(text.encode("utf-8"))
        print(out / name)
    if out == ASSETS:
        sync_mark_cpp()


if __name__ == "__main__":
    main()
