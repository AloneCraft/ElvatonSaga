# 原作の ROM の文字（1 文字 8×8 の点）を、なめらかな輪郭の書体 EvsGame にする（決定記録 DEC-354）。
# 使い方：python -I Tools/font/evs_font.py <ROM のパス> [出力フォルダー（既定 Work/Fonts）]
# 出すもの：EvsGame-Regular.ttf（書体）・preview.png（見本の画像。字の絵そのものも並べる）
# ROM は読むだけで、書き換えない・プロジェクトに入れない。ROM の文字の形は、配布の前に権利の確認の対象（DEC-065）。
# ひらがなは、見本の画像（ExternalFonts/hiragana_sample.jpg）があれば、それをなぞった輪郭を使う（trace_sample.py）。
# なめらかにする決まり（DEC-354）：斜めの段差を 45 度の線に、角を小さな丸みにする。字の骨格は変えない。
# 濁点・半濁点は、元の字と組み合わせた 1 文字にする。ROM に無い字は、同じ 8×8 の決まりで描き足す（DRAWN）。
# 外の部品（Pillow・fontTools）を使わず、標準の部品だけで TrueType と PNG を書く。
import math
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))
import extract_original_rom as rom_tool  # 文字のコードと字の対応（ROWS・CODE・DAKU・HANDAKU）をそのまま使う
sys.path.insert(0, HERE)
import trace_sample  # noqa: E402  ひらがなの見本の画像をなぞる

PX = 128  # 1 点の大きさ（書体の単位）。8 点 = 1024 = 1 em
UPM = 1024
CORNER_R = 0.30  # 角の丸みの大きさ（点）。短い辺の半分を超えない
MIN_STAIR_EDGES = 3  # 段差の連なりを斜めにするのに要る辺の数（1 点ずつの辺）

# 字の絵の置き場所：CHR の最後の 4KB の、タイル番号 = 文字のコード（0x80〜0xFF）。
CHR_PAGE_SIZE = 0x1000
CHR_OFFSET_IN_FILE = 16 + 0x20000  # iNES の見出し 16 バイト + PRG 128KB


# ---------------------------------------------------------------------------------------------
# ROM から字を取り出す
# ---------------------------------------------------------------------------------------------
def load_rom_glyphs(rom_path):
    """{文字: 8 行の点の並び（上の行が先。1 = 墨）} を返す。ROM の指紋が違えば止まる。"""
    data = open(rom_path, 'rb').read()
    import hashlib
    sha1 = hashlib.sha1(data).hexdigest()
    if sha1 != rom_tool.EXPECTED_SHA1:
        sys.exit('ROM の指紋が違う（%s）。改造されていない元の形の ROM を渡す' % sha1)
    chr_data = data[CHR_OFFSET_IN_FILE:]
    page = chr_data[len(chr_data) - CHR_PAGE_SIZE:]
    glyphs = {}
    for code, ch in rom_tool.CODE.items():
        tile = page[code * 16:code * 16 + 16]
        rows = []
        for y in range(8):
            rows.append([1 if ((tile[y] >> (7 - x)) & 1) or ((tile[y + 8] >> (7 - x)) & 1) else 0 for x in range(8)])
        glyphs[ch] = rows
    return glyphs


def parse_rows(text):
    """'#' と '.' の文字列（1 行 = 1 行の点）を、8 行 × 8 列の点の並びにする。足りない所は空白で埋める。"""
    # 先頭の空行は字を下へ置くための行なので、削らない
    rows = [list(r) for r in text.split('\n')]
    out = []
    for y in range(8):
        r = rows[y] if y < len(rows) else []
        out.append([1 if x < len(r) and r[x] == '#' else 0 for x in range(8)])
    return out


# ROM に無い字の描き足し（同じ 8×8 の決まり：数字や G・H・M・P と同じ、左右 1 点の余白と 7 行の高さ）。
def _caps(*lines):
    return '\n'.join('.' + ln + '.' for ln in lines)


DRAWN = {
    'A': _caps('..##..', '.#..#.', '#....#', '#....#', '######', '#....#', '#....#'),
    'B': _caps('#####.', '#....#', '#....#', '#####.', '#....#', '#....#', '#####.'),
    'C': _caps('.####.', '#....#', '#.....', '#.....', '#.....', '#....#', '.####.'),
    'D': _caps('#####.', '#....#', '#....#', '#....#', '#....#', '#....#', '#####.'),
    'E': _caps('######', '#.....', '#.....', '#####.', '#.....', '#.....', '######'),
    'F': _caps('######', '#.....', '#.....', '#####.', '#.....', '#.....', '#.....'),
    'I': _caps('.####.', '..##..', '..##..', '..##..', '..##..', '..##..', '.####.'),
    'J': _caps('....##', '.....#', '.....#', '.....#', '.....#', '#....#', '.####.'),
    'K': _caps('#...#.', '#..#..', '#.#...', '##....', '#.#...', '#..#..', '#...#.'),
    'L': _caps('#.....', '#.....', '#.....', '#.....', '#.....', '#.....', '######'),
    'N': _caps('#....#', '##...#', '#.#..#', '#..#.#', '#...##', '#....#', '#....#'),
    'O': _caps('.####.', '#....#', '#....#', '#....#', '#....#', '#....#', '.####.'),
    'Q': _caps('.####.', '#....#', '#....#', '#....#', '#..#.#', '#...#.', '.###.#'),
    'R': _caps('#####.', '#....#', '#....#', '#####.', '#.#...', '#..#..', '#...##'),
    'S': _caps('.####.', '#....#', '#.....', '.####.', '.....#', '#....#', '.####.'),
    'T': _caps('######', '..##..', '..##..', '..##..', '..##..', '..##..', '..##..'),
    'U': _caps('#....#', '#....#', '#....#', '#....#', '#....#', '#....#', '.####.'),
    'V': _caps('#....#', '#....#', '#....#', '#....#', '.#..#.', '.#..#.', '..##..'),
    'W': _caps('#....#', '#....#', '#....#', '#.##.#', '#.##.#', '##..##', '#....#'),
    'X': _caps('#....#', '.#..#.', '..##..', '..##..', '..##..', '.#..#.', '#....#'),
    'Y': _caps('#....#', '.#..#.', '..##..', '..##..', '..##..', '..##..', '..##..'),
    'Z': _caps('######', '.....#', '....#.', '...#..', '..#...', '.#....', '######'),
    # 句読点と括弧（行は上から。1 行目は空白の行）
    '、': '\n\n\n\n\n..##....\n...#....\n..#.....',
    '。': '\n\n\n\n.##.....\n#..#....\n#..#....\n.##.....',
    '・': '\n\n\n\n...##...\n...##...\n',
    '「': '\n.####...\n.#......\n.#......\n.#......\n.#......\n.#......\n',
    '」': '\n......#.\n......#.\n......#.\n......#.\n......#.\n....####\n',
}


def all_base_glyphs(rom_glyphs):
    glyphs = dict(rom_glyphs)
    for ch, text in DRAWN.items():
        if ch not in glyphs:
            glyphs[ch] = parse_rows(text)
    return glyphs


def compose_dakuten(glyphs):
    """濁点・半濁点を元の字と組み合わせた 1 文字にする。印は 8×8 の右上へ寄せ、元の字の同じ位置の点は抜く。"""
    out = {}
    marks = [(rom_tool.DAKU, glyphs.get('゛')), (rom_tool.HANDAKU, glyphs.get('゜'))]
    for table, mark in marks:
        if mark is None:
            continue
        # 印の点の範囲
        ys = [y for y in range(8) for x in range(8) if mark[y][x]]
        xs = [x for y in range(8) for x in range(8) if mark[y][x]]
        if not ys:
            continue
        x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
        w = x1 - x0 + 1
        for base, voiced in table.items():
            if base not in glyphs:
                continue
            canvas = [row[:] for row in glyphs[base]]
            dx = 8 - w - x0  # 印の右端を右の端（1 点内側まで）へ
            dx = max(0, dx)
            for y in range(8):
                for x in range(8):
                    if mark[y][x]:
                        nx = x + dx
                        ny = y - y0  # 印の上端を上の端へ
                        if 0 <= nx < 8 and 0 <= ny < 8:
                            canvas[ny][nx] = 1
            out[voiced] = canvas
    return out


# ---------------------------------------------------------------------------------------------
# 点の並び → なめらかな輪郭
# ---------------------------------------------------------------------------------------------
def trace_loops(bitmap):
    """点の並び（8 行）の外の縁を、時計回りの輪の並び（外側）と反時計回り（穴）で返す。座標は点の単位、y は上向き。"""
    edges = []  # (始点, 終点)
    h = len(bitmap)
    w = len(bitmap[0])

    def ink(x, y):
        return 0 <= x < w and 0 <= y < h and bitmap[y][x] == 1

    for y in range(h):
        for x in range(w):
            if not bitmap[y][x]:
                continue
            fx, fy = x, h - 1 - y  # 上の行が上（y が大きい）
            if not ink(x, y - 1):  # 上が空き：左 → 右
                edges.append(((fx, fy + 1), (fx + 1, fy + 1)))
            if not ink(x + 1, y):  # 右が空き：上 → 下
                edges.append(((fx + 1, fy + 1), (fx + 1, fy)))
            if not ink(x, y + 1):  # 下が空き：右 → 左
                edges.append(((fx + 1, fy), (fx, fy)))
            if not ink(x - 1, y):  # 左が空き：下 → 上
                edges.append(((fx, fy), (fx, fy + 1)))
    out_from = {}
    for e in edges:
        out_from.setdefault(e[0], []).append(e)
    used = set()
    loops = []

    def turn_rank(d_in, d_out):
        # 右へ曲がる > まっすぐ > 左へ曲がる の順。斜めに触れる点は別々の輪にする。
        cross = d_in[0] * d_out[1] - d_in[1] * d_out[0]
        return 0 if cross < 0 else (1 if cross == 0 else 2)

    for e in edges:
        if e in used:
            continue
        loop = []
        cur = e
        while cur not in used:
            used.add(cur)
            loop.append(cur[0])
            d_in = (cur[1][0] - cur[0][0], cur[1][1] - cur[0][1])
            nexts = [n for n in out_from.get(cur[1], []) if n not in used]
            if not nexts:
                break
            nexts.sort(key=lambda n: turn_rank(d_in, (n[1][0] - n[0][0], n[1][1] - n[0][1])))
            cur = nexts[0]
        loops.append(loop)
    return [remove_collinear([(float(x), float(y)) for x, y in loop]) for loop in loops]


def remove_collinear(pts):
    changed = True
    while changed and len(pts) > 3:
        changed = False
        for i in range(len(pts)):
            a, b, c = pts[i - 1], pts[i], pts[(i + 1) % len(pts)]
            if abs((b[0] - a[0]) * (c[1] - b[1]) - (b[1] - a[1]) * (c[0] - b[0])) < 1e-9:
                pts.pop(i)
                changed = True
                break
    return pts


def _cross(a, b):
    return a[0] * b[1] - a[1] * b[0]


def diagonalize(loop):
    """1 点ずつの辺が 2 方向を交互に続く段差（階段）を、45 度の 1 本の線にする。
    連なりの先頭の辺の真ん中から最後の辺の真ん中までを結ぶ（階段の角の真ん中を通るので、面積はほぼ変わらない）。"""
    n = len(loop)
    if n < 4:
        return loop
    edges = [(loop[(i + 1) % n][0] - loop[i][0], loop[(i + 1) % n][1] - loop[i][1]) for i in range(n)]
    unit = [abs(abs(e[0]) + abs(e[1]) - 1.0) < 1e-9 for e in edges]
    if not any(unit):
        return loop
    # 階段の途中ではない所（長い辺、または 1 つ前と同じ向きの辺）から数え始める
    def continues(i):  # 辺 i が、辺 i-1 と階段でつながるか（どちらも 1 点で、向きが直角）
        a, b = edges[i - 1], edges[i]
        return unit[i] and unit[i - 1] and (a[0] * b[0] + a[1] * b[1]) == 0
    start = next((i for i in range(n) if not continues(i)), None)
    if start is None:
        return loop
    runs = []  # (辺の始め, 辺の数)
    i = 0
    while i < n:
        k = (start + i) % n
        if unit[k]:
            length = 1
            while i + length < n and continues((start + i + length) % n):
                # 階段は 2 方向の交互。3 つ目の辺は 1 つ前の前の辺と同じ向きでなければならない
                if length >= 2 and edges[(start + i + length) % n] != edges[(start + i + length - 2) % n]:
                    break
                length += 1
            runs.append((k, length))
            i += length
        else:
            i += 1
    out = []
    in_run = {}
    for k, length in runs:
        if length >= MIN_STAIR_EDGES:
            in_run[k] = length
    i = 0
    while i < n:
        k = (start + i) % n
        if k in in_run:
            length = in_run[k]
            a = loop[k]
            first_mid = ((a[0] + loop[(k + 1) % n][0]) / 2.0, (a[1] + loop[(k + 1) % n][1]) / 2.0)
            last = (k + length - 1) % n
            last_mid = ((loop[last][0] + loop[(last + 1) % n][0]) / 2.0, (loop[last][1] + loop[(last + 1) % n][1]) / 2.0)
            out.extend([a, first_mid, last_mid])
            i += length
        else:
            out.append(loop[k])
            i += 1
    out = remove_collinear(out)
    return out if len(out) >= 3 else loop


def round_corners(loop, radius=CORNER_R):
    """各頂点を、頂点を制御点にした 2 次曲線で丸める。TrueType の点（x, y, 曲線上か）の並びを返す。"""
    n = len(loop)
    pts = []
    for i in range(n):
        p, v, nx = loop[i - 1], loop[i], loop[(i + 1) % n]
        dp = (p[0] - v[0], p[1] - v[1])
        dn = (nx[0] - v[0], nx[1] - v[1])
        lp = math.hypot(*dp)
        ln = math.hypot(*dn)
        r = min(radius, lp / 2.0, ln / 2.0)
        a = (v[0] + dp[0] / lp * r, v[1] + dp[1] / lp * r)
        b = (v[0] + dn[0] / ln * r, v[1] + dn[1] / ln * r)
        pts.append((a[0], a[1], True))
        pts.append((v[0], v[1], False))
        pts.append((b[0], b[1], True))
    return pts


def smooth_glyph(bitmap):
    """点の並び → 丸めた輪郭（TrueType の点の並びの並び。単位は書体の単位）。"""
    contours = []
    for loop in trace_loops(bitmap):
        if len(loop) < 3:
            continue
        loop = diagonalize(loop)
        pts = round_corners(loop)
        contours.append([(int(round(x * PX)), int(round(y * PX)), on) for x, y, on in pts])
    return contours


# ---------------------------------------------------------------------------------------------
# TrueType を書く
# ---------------------------------------------------------------------------------------------
def _pad4(b):
    return b + b'\x00' * ((4 - len(b) % 4) % 4)


def _checksum(b):
    b = _pad4(b)
    return sum(struct.unpack('>%dI' % (len(b) // 4), b)) & 0xFFFFFFFF


def glyf_bytes(contours):
    if not contours:
        return b''
    xs = [p[0] for c in contours for p in c]
    ys = [p[1] for c in contours for p in c]
    data = struct.pack('>hhhhh', len(contours), min(xs), min(ys), max(xs), max(ys))
    end = -1
    ends = []
    for c in contours:
        end += len(c)
        ends.append(end)
    data += struct.pack('>%dH' % len(ends), *ends)
    data += struct.pack('>H', 0)  # 命令なし
    flags = bytes(1 if p[2] else 0 for c in contours for p in c)
    data += flags
    prev = 0
    for c in contours:
        for p in c:
            data += struct.pack('>h', p[0] - prev)
            prev = p[0]
    prev = 0
    for c in contours:
        for p in c:
            data += struct.pack('>h', p[1] - prev)
            prev = p[1]
    return _pad4(data)


def cmap_format4(mapping):
    """{コードポイント: 字の番号}（BMP だけ）の cmap 表。"""
    items = sorted(mapping.items())
    segs = []  # (開始, 終了, 差)
    for cp, gid in items:
        if segs and cp == segs[-1][1] + 1 and (gid - cp) % 65536 == segs[-1][2] % 65536:
            segs[-1][1] = cp
        else:
            segs.append([cp, cp, gid - cp])
    segs.append([0xFFFF, 0xFFFF, 1])
    seg_count = len(segs)
    pow2 = 1
    while pow2 * 2 <= seg_count:
        pow2 *= 2
    search_range = pow2 * 2
    entry_selector = int(math.log2(pow2))
    range_shift = seg_count * 2 - search_range
    sub = struct.pack('>HHHHHHH', 4, 0, 0, seg_count * 2, search_range, entry_selector, range_shift)
    sub += struct.pack('>%dH' % seg_count, *[s[1] for s in segs])
    sub += struct.pack('>H', 0)
    sub += struct.pack('>%dH' % seg_count, *[s[0] for s in segs])
    sub += struct.pack('>%dh' % seg_count, *[((s[2] + 32768) % 65536) - 32768 for s in segs])
    sub += struct.pack('>%dH' % seg_count, *([0] * seg_count))
    sub = sub[:2] + struct.pack('>H', len(sub)) + sub[4:]
    return struct.pack('>HH', 0, 1) + struct.pack('>HHI', 3, 1, 12) + sub


def name_table(family, style='Regular', version='Version 1.000'):
    entries = [
        (1, family), (2, style), (3, '%s-%s' % (family, style)), (4, '%s %s' % (family, style)),
        (5, version), (6, '%s-%s' % (family, style)),
        (13, 'Generated from the ROM glyph shapes of the original game by Tools/font/evs_font.py. Rights check pending (DEC-065).'),
    ]
    strings = b''
    records = b''
    for name_id, text in entries:
        raw = text.encode('utf-16-be')
        records += struct.pack('>HHHHHH', 3, 1, 0x409, name_id, len(raw), len(strings))
        strings += raw
    header = struct.pack('>HHH', 0, len(entries), 6 + 12 * len(entries))
    return header + records + strings


def build_ttf(glyph_list, family='EvsGame'):
    """glyph_list: [(コードポイントか None、名前、輪郭の並び、幅)]。0 番目は .notdef。"""
    glyfs = [glyf_bytes(g[2]) for g in glyph_list]
    loca = b''
    offset = 0
    for g in glyfs:
        loca += struct.pack('>I', offset)
        offset += len(g)
    loca += struct.pack('>I', offset)
    all_pts = [p for g in glyph_list for c in g[2] for p in c]
    x_min = min([p[0] for p in all_pts] + [0])
    y_min = min([p[1] for p in all_pts] + [0])
    x_max = max([p[0] for p in all_pts] + [UPM])
    y_max = max([p[1] for p in all_pts] + [UPM])
    ascent, descent = 920, -200
    head = struct.pack('>IIIIHHqqhhhhHHhhh', 0x00010000, 0x00010000, 0, 0x5F0F3CF5, 0x0003, UPM, 0, 0,
                       x_min, y_min, x_max, y_max, 0, 8, 2, 1, 0)
    max_w = max(g[3] for g in glyph_list)
    hhea = struct.pack('>IhhhHhhhhhhhhhhhH', 0x00010000, ascent, descent, 0, max_w, 0, 0, x_max, 1, 0, 0, 0, 0, 0, 0, 0, len(glyph_list))
    pts_max = max([sum(len(c) for c in g[2]) for g in glyph_list] + [0])
    cont_max = max([len(g[2]) for g in glyph_list] + [0])
    maxp = struct.pack('>IHHHHHHHHHHHHHH', 0x00010000, len(glyph_list), pts_max, cont_max, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0)
    # 左の余白は、輪郭の左端の実際の値にする（0 にすると、字が枠の左端へ寄せて描かれる）。
    hmtx = b''.join(struct.pack('>Hh', g[3], min(p[0] for c in g[2] for p in c) if g[2] else 0) for g in glyph_list)
    mapping = {g[0]: i for i, g in enumerate(glyph_list) if g[0] is not None and g[0] < 0xFFFF}
    cps = sorted(mapping)
    os2 = struct.pack('>HhHHHhhhhhhhhhhh', 4, 512, 400, 5, 0, 512, 512, 0, 0, 512, 512, 0, 0, 51, 512, 0)
    os2 += bytes(10)
    os2 += struct.pack('>IIII', 0x00000001, 0x68000000, 0, 0)  # Basic Latin・かな・CJK 記号（目安）
    os2 += b'EVS '
    os2 += struct.pack('>HHHhhhHHIIhhHHH', 0x0040, cps[0] if cps else 0, cps[-1] if cps else 0, ascent, descent, 0, ascent, -descent,
                       0x00020000, 0, 0, 896, 0, 0x20, 0)
    post = struct.pack('>IIhhIIIII', 0x00030000, 0, -100, 50, 0, 0, 0, 0, 0)
    tables = {
        b'OS/2': os2, b'cmap': cmap_format4(mapping), b'glyf': b''.join(glyfs), b'head': head, b'hhea': hhea,
        b'hmtx': hmtx, b'loca': loca, b'maxp': maxp, b'name': name_table(family), b'post': post,
    }
    # head の indexToLocFormat（最後の 2 バイトのひとつ前）を長い形（1）にする
    h = bytearray(tables[b'head'])
    struct.pack_into('>h', h, 50, 1)
    tables[b'head'] = bytes(h)
    tags = sorted(tables)
    num = len(tags)
    pow2 = 1
    while pow2 * 2 <= num:
        pow2 *= 2
    header = struct.pack('>IHHHH', 0x00010000, num, pow2 * 16, int(math.log2(pow2)), num * 16 - pow2 * 16)
    offset = 12 + 16 * num
    directory = b''
    body = b''
    for tag in tags:
        data = tables[tag]
        directory += struct.pack('>4sIII', tag, _checksum(data), offset + len(body), len(data))
        body += _pad4(data)
    font = header + directory + body
    adjust = (0xB1B0AFBA - _checksum(font)) & 0xFFFFFFFF
    # head の checkSumAdjustment（先頭から 8 バイト目）を書く
    head_offset = next(struct.unpack('>I', directory[i * 16 + 8:i * 16 + 12])[0] for i in range(num) if directory[i * 16:i * 16 + 4] == b'head')
    font = bytearray(font)
    struct.pack_into('>I', font, head_offset + 8, adjust)
    return bytes(font)


def make_glyph_list(rom_glyphs, sample_glyphs=None):
    """.notdef・空白・すべての字（ROM と描き足しと濁点の組み合わせ）の並び。"""
    base = all_base_glyphs(rom_glyphs)
    base.update(compose_dakuten(base))
    notdef = [[(128, 0, True), (128, 896, True), (896, 896, True), (896, 0, True)], [(256, 128, True), (768, 128, True), (768, 768, True), (256, 768, True)]]
    glyph_list = [(None, '.notdef', notdef, UPM), (0x20, 'space', [], UPM)]
    # '゛' と '゜' は単独の字としても残す
    # 見本があるときは、見本をなぞった字だけを入れる。ほかの字（カタカナ・数字・記号）は、点の形が出ないように M PLUS Rounded に任せる
    chars = sample_glyphs if sample_glyphs else base
    for ch in sorted(chars, key=ord):
        if ord(ch) > 0xFFFE:
            continue
        contours = sample_glyphs[ch] if sample_glyphs else smooth_glyph(base[ch])
        glyph_list.append((ord(ch), 'uni%04X' % ord(ch), contours, UPM))
    return glyph_list, base


# ---------------------------------------------------------------------------------------------
# 見本の画像（PNG）
# ---------------------------------------------------------------------------------------------
def flatten(contour, steps=6):
    """TrueType の点の並び（曲線上と曲線外が交互）を、直線の列にする。"""
    n = len(contour)
    pts = []
    # 曲線外どうしが続く所は考えない（この書体は交互に並べている）
    i = 0
    # 曲線上の点から始める
    start = next(k for k in range(n) if contour[k][2])
    seq = [contour[(start + k) % n] for k in range(n)]
    pts.append((seq[0][0], seq[0][1]))
    k = 1
    while k <= n:
        p = seq[k % n]
        if p[2]:
            pts.append((p[0], p[1]))
            k += 1
        else:
            q = seq[(k + 1) % n]
            p0 = pts[-1]
            for s in range(1, steps + 1):
                t = s / steps
                x = (1 - t) ** 2 * p0[0] + 2 * (1 - t) * t * p[0] + t * t * q[0]
                y = (1 - t) ** 2 * p0[1] + 2 * (1 - t) * t * p[1] + t * t * q[1]
                pts.append((x, y))
            k += 2
    return pts


def rasterize(contours, size, oversample=4):
    """輪郭を size×size の濃さ（0〜255）の並びにする。向きの数え方は nonzero。y は上向き（UPM 単位）。"""
    scale = size / float(UPM)
    polys = [[(x * scale, y * scale) for x, y in flatten(c)] for c in contours]
    cov = [[0.0] * size for _ in range(size)]
    for row in range(size):
        for sub in range(oversample):
            y = size - row - (sub + 0.5) / oversample  # 画面の上が大きい y
            xs = []
            for poly in polys:
                m = len(poly)
                for i in range(m):
                    (x0, y0), (x1, y1) = poly[i], poly[(i + 1) % m]
                    if (y0 <= y < y1) or (y1 <= y < y0):
                        t = (y - y0) / (y1 - y0)
                        xs.append((x0 + t * (x1 - x0), 1 if y1 > y0 else -1))
            xs.sort()
            winding = 0
            for i in range(len(xs) - 1):
                winding += xs[i][1]
                if winding != 0:
                    a, b = xs[i][0], xs[i + 1][0]
                    for px in range(max(0, int(math.floor(a))), min(size, int(math.ceil(b)))):
                        left = max(a, px)
                        right = min(b, px + 1)
                        if right > left:
                            cov[row][px] += (right - left) / oversample
    return [[min(255, int(round(v * 255))) for v in r] for r in cov]


def write_png(path, pixels):
    h = len(pixels)
    w = len(pixels[0])
    raw = b''.join(b'\x00' + bytes(r) for r in pixels)

    def chunk(tag, data):
        c = struct.pack('>I', len(data)) + tag + data
        return c + struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff)

    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 0, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    open(path, 'wb').write(png)


def render_preview(glyph_list, base, path, cell=64, cols=16):
    """上に滑らかな字、下に元の点の字を並べた見本。"""
    chars = [g for g in glyph_list if g[0] is not None and g[0] != 0x20]
    rows = (len(chars) + cols - 1) // cols
    pad = 4
    cw = cell + pad
    height = rows * (cw * 2) + pad
    width = cols * cw + pad
    img = [[255] * width for _ in range(height)]
    for idx, g in enumerate(chars):
        cx = (idx % cols) * cw + pad
        cy = (idx // cols) * cw * 2 + pad
        smooth = rasterize(g[2], cell)
        for y in range(cell):
            for x in range(cell):
                img[cy + y][cx + x] = 255 - smooth[y][x]
        bitmap = base.get(chr(g[0]))
        if bitmap:
            ps = cell // 8
            for y in range(8):
                for x in range(8):
                    if bitmap[y][x]:
                        for yy in range(ps):
                            for xx in range(ps):
                                img[cy + cw + y * ps + yy][cx + x * ps + xx] = 40
    write_png(path, img)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    rom_path = sys.argv[1]
    out_dir = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, '..', '..', 'Work', 'Fonts')
    os.makedirs(out_dir, exist_ok=True)
    rom_glyphs = load_rom_glyphs(rom_path)
    sample_path = os.path.join(HERE, '..', '..', 'ExternalFonts', 'hiragana_sample.jpg')
    sample = trace_sample.load_sample_glyphs(sample_path) if os.path.exists(sample_path) else None
    glyph_list, base = make_glyph_list(rom_glyphs, sample)
    ttf = build_ttf(glyph_list)
    ttf_path = os.path.join(out_dir, 'EvsGame-Regular.ttf')
    open(ttf_path, 'wb').write(ttf)
    render_preview(glyph_list, base, os.path.join(out_dir, 'preview.png'))
    print('書いた：%s（字 %d 個）・preview.png' % (ttf_path, len(glyph_list)))


if __name__ == '__main__':
    main()
