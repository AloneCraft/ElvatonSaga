# 利用者が渡したひらがなの見本の画像をなぞって、書体の輪郭にする。
# evs_font.py が、ExternalFonts/hiragana_sample.jpg があるときに呼ぶ。見本は Git に入れない（ROM の字形が元なので、DEC-065 の確認の対象）。
# 見本の並び：横 10 列 × 縦 8 行の等間隔。文字の順は ROWS のとおり。「を」は見本に無いので、同じ太さの線で描き足す。
# 画像の読み込みは Windows の標準の部品（PowerShell の System.Drawing）を使う。外の部品は要らない。
import math
import os
import subprocess
import tempfile

ROWS = [
    'あいうぇえおかがきぎ',
    'くぐけげこごさざしじ',
    'すずせぜそぞただちぢ',
    'っつづてでとどなにぬ',
    'ねのはばぱひびぴふぶ',
    'ぷへべぺほぼぽまみむ',
    'めもゃやゅゆょよらり',
    'るれろわん',
]
COLS = 10
EM_UNITS = 1024
THRESHOLD = 128.0
# 線の太さ（1 文字の幅 1024 のとき）。漢字を受け持つ M PLUS Rounded 1c の「一」77・「丨」84（幅 1000）に、
# ゲームでの倍率 1.05 を掛けた値にそろえる。見本の線は約 133 で、漢字の 1.6 倍の太さだった（利用者の指摘 2026-12-22）。
STROKE_UNITS = 86.0
BOTTOM_UNITS = -60  # 行の下端（大きい字の下）を置く高さ


def read_gray(image_path):
    """画像を、明るさ 0〜255 の行の並びにする。"""
    raw = os.path.join(tempfile.gettempdir(), 'evs_font_sample_%d.raw' % os.getpid())
    script = r'''
Add-Type -AssemblyName System.Drawing
$b = New-Object System.Drawing.Bitmap($env:EVS_IMG)
$w = $b.Width; $h = $b.Height
$rect = New-Object System.Drawing.Rectangle(0, 0, $w, $h)
$d = $b.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
$buf = New-Object byte[] ($d.Stride * $h)
[System.Runtime.InteropServices.Marshal]::Copy($d.Scan0, $buf, 0, $buf.Length)
$b.UnlockBits($d)
$gray = New-Object byte[] ($w * $h)
for ($y = 0; $y -lt $h; $y++) {
  $row = $y * $d.Stride
  for ($x = 0; $x -lt $w; $x++) { $gray[$y * $w + $x] = $buf[$row + $x * 3 + 1] }
}
[System.IO.File]::WriteAllBytes($env:EVS_RAW, $gray)
"$w $h"
'''
    env = dict(os.environ, EVS_IMG=os.path.abspath(image_path), EVS_RAW=raw)
    out = subprocess.run(['powershell', '-NoProfile', '-NonInteractive', '-Command', script],
                         env=env, capture_output=True, text=True, check=True).stdout.split()
    w, h = int(out[-2]), int(out[-1])
    data = open(raw, 'rb').read()
    os.remove(raw)
    return [list(data[y * w:(y + 1) * w]) for y in range(h)]


# 見本に無い「を」の線（200 × 200 の升の中の点。上が 0）
WO_STROKES = [
    [(46, 52), (80, 50), (112, 45), (146, 38)],
    [(100, 16), (86, 52), (66, 86), (38, 122)],
    [(64, 96), (90, 82), (112, 88), (118, 110), (117, 140)],
    [(166, 88), (134, 104), (96, 122), (66, 142), (58, 160), (66, 175), (92, 184), (128, 186), (162, 183)],
]


def _spline(points, step=12):
    """点を順に通るなめらかな線（Catmull-Rom）を、細かい折れ線にする。"""
    pts = [points[0]] + points + [points[-1]]
    out = []
    for i in range(1, len(pts) - 2):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[i + 1], pts[i + 2]
        for s in range(step):
            t = s / step
            out.append(tuple(
                0.5 * (2 * p1[k] + (-p0[k] + p2[k]) * t + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * t * t
                       + (-p0[k] + 3 * p1[k] - 3 * p2[k] + p3[k]) * t ** 3) for k in (0, 1)))
    out.append(points[-1])
    return out


def draw_strokes(gray, strokes, ox, oy, width):
    """両端の丸い一定の太さの線を、画像へ描き足す（縁は 1 点幅でぼかす）。"""
    r = width / 2.0
    for stroke in strokes:
        line = _spline(stroke)
        for (x0, y0), (x1, y1) in zip(line, line[1:]):
            x0, y0, x1, y1 = x0 + ox, y0 + oy, x1 + ox, y1 + oy
            dx, dy = x1 - x0, y1 - y0
            length2 = dx * dx + dy * dy
            for y in range(int(min(y0, y1) - r - 2), int(max(y0, y1) + r + 3)):
                for x in range(int(min(x0, x1) - r - 2), int(max(x0, x1) + r + 3)):
                    if not (0 <= y < len(gray) and 0 <= x < len(gray[0])):
                        continue
                    t = 0.0 if length2 == 0 else max(0.0, min(1.0, ((x - x0) * dx + (y - y0) * dy) / length2))
                    d = math.hypot(x - x0 - t * dx, y - y0 - t * dy)
                    v = int(max(0.0, min(1.0, d - r + 0.5)) * 255)
                    if v < gray[y][x]:
                        gray[y][x] = v


def stroke_width(gray):
    """見本の線の太さ（点）。「し」の縦の線を横に切って測る。"""
    cell_w, cell_h = len(gray[0]) / COLS, len(gray) / len(ROWS)
    col = ROWS[1].index('し')
    y = int(cell_h * 1.4)
    run, runs = 0, []
    for x in range(int(cell_w * col), int(cell_w * (col + 1))):
        if gray[y][x] < THRESHOLD:
            run += 1
        elif run:
            runs.append(run)
            run = 0
    return runs[0] if runs else cell_w * 0.11


def thin_strokes(gray, inset):
    """線を両側から inset 点ずつ細くした画像を返す。縁からの距離を測り、inset だけ内側を新しい境目にする。"""
    h, w = len(gray), len(gray[0])
    reach = inset + 1.5
    near = {}
    for loop in contour_loops(gray):
        for i in range(len(loop)):
            (x0, y0), (x1, y1) = loop[i - 1], loop[i]
            dx, dy = x1 - x0, y1 - y0
            length2 = dx * dx + dy * dy
            for y in range(max(0, math.ceil(min(y0, y1) - reach)), min(h, int(max(y0, y1) + reach) + 1)):
                for x in range(max(0, math.ceil(min(x0, x1) - reach)), min(w, int(max(x0, x1) + reach) + 1)):
                    if gray[y][x] >= THRESHOLD:
                        continue
                    t = 0.0 if length2 == 0 else max(0.0, min(1.0, ((x - x0) * dx + (y - y0) * dy) / length2))
                    d = math.hypot(x - x0 - t * dx, y - y0 - t * dy)
                    if d < near.get((x, y), 1e9):
                        near[(x, y)] = d
    out = [[0.0 if v < THRESHOLD else 255.0 for v in row] for row in gray]
    for (x, y), d in near.items():
        out[y][x] = max(0.0, min(255.0, THRESHOLD - (d - inset) * 100.0))
    return out


def contour_loops(gray):
    """明るさが境目（128）を横切る線を、閉じた輪の並びにする（点の間は比例でならす）。"""
    h, w = len(gray), len(gray[0])

    def val(x, y):
        return gray[y][x] if 0 <= x < w and 0 <= y < h else 255

    def cross_h(x, y):  # (x,y)-(x+1,y) の間
        a, b = val(x, y), val(x + 1, y)
        return (x + (THRESHOLD - a) / (b - a), y)

    def cross_v(x, y):  # (x,y)-(x,y+1) の間
        a, b = val(x, y), val(x, y + 1)
        return (x, y + (THRESHOLD - a) / (b - a))

    links = {}

    def link(a, b):
        links.setdefault(a, []).append(b)
        links.setdefault(b, []).append(a)

    for y in range(-1, h):
        for x in range(-1, w):
            tl, tr, br, bl = val(x, y) < THRESHOLD, val(x + 1, y) < THRESHOLD, val(x + 1, y + 1) < THRESHOLD, val(x, y + 1) < THRESHOLD
            if tl == tr == br == bl:
                continue
            top, right, bottom, left = ('h', x, y), ('v', x + 1, y), ('h', x, y + 1), ('v', x, y)
            cut = [e for e, on in ((top, tl != tr), (right, tr != br), (bottom, bl != br), (left, tl != bl)) if on]
            if len(cut) == 2:
                link(cut[0], cut[1])
            else:  # 斜めに向かい合う 2 点が墨：中央の明るさで、つなぐ向きを決める
                center = (val(x, y) + val(x + 1, y) + val(x + 1, y + 1) + val(x, y + 1)) / 4.0 < THRESHOLD
                if tl == center:
                    link(top, right)
                    link(bottom, left)
                else:
                    link(top, left)
                    link(bottom, right)
    loops, used = [], set()
    for start in links:
        if start in used:
            continue
        loop, prev, cur = [], None, start
        while cur not in used:
            used.add(cur)
            loop.append(cross_h(cur[1], cur[2]) if cur[0] == 'h' else cross_v(cur[1], cur[2]))
            a, b = links[cur]
            prev, cur = cur, (b if a == prev else a)
        if len(loop) >= 8:
            loops.append(loop)
    return loops


def _simplify(points, eps):
    """開いた折れ線の点を減らす（Douglas-Peucker）。"""
    if len(points) < 3:
        return points
    (ax, ay), (bx, by) = points[0], points[-1]
    dx, dy = bx - ax, by - ay
    norm = math.hypot(dx, dy) or 1e-9
    far, index = 0.0, 0
    for i in range(1, len(points) - 1):
        d = abs(dx * (points[i][1] - ay) - dy * (points[i][0] - ax)) / norm
        if d > far:
            far, index = d, i
    if far <= eps:
        return [points[0], points[-1]]
    return _simplify(points[:index + 1], eps)[:-1] + _simplify(points[index:], eps)


def simplify_loop(loop, eps=0.9):
    half = max(range(len(loop)), key=lambda i: (loop[i][0] - loop[0][0]) ** 2 + (loop[i][1] - loop[0][1]) ** 2)
    return _simplify(loop[:half + 1], eps)[:-1] + _simplify(loop[half:] + loop[:1], eps)[:-1]


def to_curves(loop):
    """折れ線の角を 2 次曲線にする。緩い曲がりは大きく、鋭い角は小さく丸める。（x, y, 曲線上か）の並び。"""
    n = len(loop)
    out = []
    for i in range(n):
        p, v, q = loop[i - 1], loop[i], loop[(i + 1) % n]
        a, b = (p[0] - v[0], p[1] - v[1]), (q[0] - v[0], q[1] - v[1])
        la, lb = math.hypot(*a) or 1e-9, math.hypot(*b) or 1e-9
        turn = math.pi - math.acos(max(-1.0, min(1.0, (a[0] * b[0] + a[1] * b[1]) / (la * lb))))
        r = 16.0 if turn < math.radians(50) else 3.0
        ra, rb = min(r, la / 2.0), min(r, lb / 2.0)
        out.append((v[0] + a[0] / la * ra, v[1] + a[1] / la * ra, True))
        out.append((v[0], v[1], False))
        out.append((v[0] + b[0] / lb * rb, v[1] + b[1] / lb * rb, True))
    return out


def _inside(point, poly):
    x, y = point
    hit = False
    for i in range(len(poly)):
        (x0, y0), (x1, y1) = poly[i - 1], poly[i]
        if (y0 > y) != (y1 > y) and x < x0 + (y - y0) / (y1 - y0) * (x1 - x0):
            hit = not hit
    return hit


def _area(poly):
    return sum(poly[i - 1][0] * poly[i][1] - poly[i][0] * poly[i - 1][1] for i in range(len(poly))) / 2.0


def load_sample_glyphs(image_path):
    """{文字: 輪郭の並び（書体の単位。y は上向き）}。見本の升に字が無ければ止まる。"""
    gray = read_gray(image_path)
    h, w = len(gray), len(gray[0])
    cell_w, cell_h = w / COLS, h / len(ROWS)
    wo_col = len(ROWS[-1])  # 最後の行の「ん」の次の空き升へ「を」を描く
    width = stroke_width(gray)
    draw_strokes(gray, WO_STROKES, cell_w * wo_col, cell_h * (len(ROWS) - 1), width)
    # 細くすると字の外側も同じだけ縮むので、その分を拡大で戻す。拡大で線も太るため、太さは拡大の後の値で合わせる。
    # 目標 t・元の太さ w・升 c のとき、(w - 2i) * c / (c - 2i) = t を i について解く。
    target = STROKE_UNITS * cell_w / EM_UNITS
    inset = cell_w * (width - target) / (2.0 * (cell_w - target))
    gray = thin_strokes(gray, inset)
    rows = ROWS[:-1] + [ROWS[-1] + 'を']

    cells = {}
    for loop in contour_loops(gray):
        xs, ys = [p[0] for p in loop], [p[1] for p in loop]
        row = min(len(rows) - 1, max(0, int((min(ys) + max(ys)) / 2.0 / cell_h)))
        col = min(COLS - 1, max(0, int((min(xs) + max(xs)) / 2.0 / cell_w)))
        cells.setdefault((row, col), []).append(loop)

    scale = EM_UNITS / (cell_w - 2.0 * inset)
    glyphs = {}
    for r, text in enumerate(rows):
        bottoms = sorted(max(p[1] for loop in cells[(r, c)] for p in loop) for c in range(len(text)))
        baseline = bottoms[int(len(bottoms) * 0.7)]
        for c, ch in enumerate(text):
            loops = cells[(r, c)]
            xs = [p[0] for loop in loops for p in loop]
            left = (min(xs) + max(xs)) / 2.0 - EM_UNITS / scale / 2.0
            contours = []
            for i, loop in enumerate(loops):
                # 画面の下向きの y を、書体の上向きにする
                pts = [((x - left) * scale, (baseline - y) * scale + BOTTOM_UNITS) for x, y in simplify_loop(loop)]
                depth = sum(1 for j, other in enumerate(loops)
                            if j != i and _inside(loop[0], other))
                want_clockwise = depth % 2 == 0  # TrueType は外側が時計回り
                if (_area(pts) < 0) != want_clockwise:
                    pts.reverse()
                contours.append([(int(round(x)), int(round(y)), on) for x, y, on in to_curves_scaled(pts, scale)])
            glyphs[ch] = contours
    return glyphs


def to_curves_scaled(pts, scale):
    """書体の単位の点を、画像の点の単位に戻してから丸める（丸めの大きさを画像の点で決めるため）。"""
    curves = to_curves([(x / scale, y / scale) for x, y in pts])
    return [(x * scale, y * scale, on) for x, y, on in curves]
