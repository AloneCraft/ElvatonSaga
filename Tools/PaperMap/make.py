# 紙の地図を描く（DEC-450）。世界のデータから、きれいな絵・しみ・でこぼこ・全部を重ねた印刷用の絵を作る。
# 使い方（プロジェクトの根元で）：python -X utf8 Tools/PaperMap/make.py W1 [--width 4096] [--print-width 4096] [--world-dir フォルダー] [--out フォルダー]
# 描くのは draw.js。Edge を画面なしで動かし、画素の数のまま受け取って PNG にする。詳しくは README.md。
import argparse, base64, glob, json, math, os, re, shutil, struct, subprocess, sys, tempfile, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
PAPER = (2400, 1697)          # draw.js の W・H と同じ
GRID = 1024                   # 地形の分類を読む細かさ
PLAIN, FOREST, MOUNTAIN, SNOW = 3, 4, 5, 10
M64 = 2 ** 64 - 1
WARP_M, WARP_WAVE_M = 200.0, 1200.0   # FEvsMaskTerrainSettings の WarpAmplitudeM・WarpWavelengthM と同じ
# 世界ごとの違い。表に無い世界は、南の描き方に「<世界の名前>全図」と書く
MAPS = {
    'W1': {'style': 'south', 'title': '南オフェーリア全図', 'age': 1.0},
    'W2': {'style': 'world', 'title': '世界地図', 'age': 0.34},
}
CASTLES = {'TWN-000008', 'TWN-000803', 'TWN-001602'}   # 名前に「城」が無くても、城の絵で描く町（ガレリア・アイスパレス・アルデラ）
LAYERS = ('clean', 'stain', 'relief', 'print')


class Fail(Exception):
    pass


def load(path):
    try:
        with open(path, encoding='utf-8-sig') as f:
            return json.load(f)
    except (OSError, ValueError) as e:
        raise Fail('世界のデータを読めません：%s（%s）' % (path, e))


def read_mask(path):
    """地形の分類（EVSMASK1・幅・高さ・1 画素 1 バイト）を GRID 四方で返す。"""
    try:
        with open(path, 'rb') as f:
            b = f.read()
    except OSError as e:
        raise Fail('地形の分類を読めません：%s（%s）' % (path, e))
    if b[:8] != b'EVSMASK1' or len(b) < 16:
        raise Fail('地形の分類の形が違います：%s' % path)
    w, h = struct.unpack('<II', b[8:16])
    if w <= 0 or h <= 0 or len(b) != 16 + w * h:
        raise Fail('地形の分類の大きさが合いません：%s' % path)
    xs = [16 + i * w // GRID for i in range(GRID)]
    return bytearray(b''.join(bytes(b[(y * h // GRID) * w + x] for x in xs) for y in range(GRID)))


def _mix(z):
    z = (z + 0x9E3779B97F4A7C15) & M64
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
    return z ^ (z >> 31)


def warped(mask, size, seed, origin):
    """分類を、ゲームの地形と同じ「ゆがめた位置」で読み直す（FEvsMaskTerrain::WarpPoint。DEC-121）。
    しないと、海岸や山が、町と主人公の丸から最大 200m ずれる。式の写しは Tools/WorldPlan/terrain_warp.py にもある。
    ここはエンジンに付いてくる Python でも動くよう、標準の部品だけで書く。ずれは 8 画素おきに求めて、間を埋める。"""
    corners = {}

    def corner(ix, iy, layer):
        key = (ix, iy, layer)
        if key not in corners:
            h = _mix(_mix(seed & M64) ^ (ix & M64))
            h = _mix(h ^ ((iy + 0x632BE59BD9B4E019) & M64))
            a = (_mix(h ^ ((layer + 0xD6E8FEB86659FD93) & M64)) >> 11) / 2 ** 53 * 2 * math.pi
            corners[key] = (math.cos(a), math.sin(a))
        return corners[key]

    def noise(x, y, layer):
        ix, iy = math.floor(x), math.floor(y)
        fx, fy = x - ix, y - iy
        u, v = fx ** 3 * (fx * (fx * 6 - 15) + 10), fy ** 3 * (fy * (fy * 6 - 15) + 10)

        def at(a, b):
            c = corner(ix + a, iy + b, layer)
            return c[0] * (fx - a) + c[1] * (fy - b)
        a, b = at(0, 0), at(0, 1)
        a += (at(1, 0) - a) * u
        b += (at(1, 1) - b) * u
        return (a + (b - a) * v) * 1.41421356237

    def shift(x, y, layer):
        return WARP_M * sum(noise(x * 2 ** k / WARP_WAVE_M, y * 2 ** k / WARP_WAVE_M, layer + k) * .5 ** k for k in range(3)) / 1.75

    cell, step = size / GRID, 8
    n = GRID // step + 1
    # 行 j・列 i の角：x（北）= size/2 − j・step・cell、y（東）= i・step・cell − size/2。ずれを画素の数に直して持つ
    grid = []
    for j in range(n):
        x = size / 2 - j * step * cell - origin[0]
        ys = [i * step * cell - size / 2 - origin[1] for i in range(n)]
        grid.append([(-shift(x, y, 2000) / cell, shift(x, y, 2100) / cell) for y in ys])
    out = bytearray(GRID * GRID)
    for r in range(GRID):
        j, g = r // step, (r % step + .5) / step
        top, low = grid[j], grid[j + 1]
        for c in range(GRID):
            i, f = c // step, (c % step + .5) / step
            a, b, d, e = top[i], top[i + 1], low[i], low[i + 1]
            dr = (a[0] + (b[0] - a[0]) * f) * (1 - g) + (d[0] + (e[0] - d[0]) * f) * g
            dc = (a[1] + (b[1] - a[1]) * f) * (1 - g) + (d[1] + (e[1] - d[1]) * f) * g
            rr = min(GRID - 1, max(0, int(r + .5 + dr)))
            cc = min(GRID - 1, max(0, int(c + .5 + dc)))
            out[r * GRID + c] = mask[rr * GRID + cc]
    return out


def sketch_mask(sketch, size):
    """分類を持たない世界（作りかけ・試験）は、山と森の楕円から作る。"""
    out = bytearray([PLAIN]) * (GRID * GRID)
    for key, cls in (('forests', FOREST), ('mountains', MOUNTAIN)):
        for e in sketch.get(key, []):
            rx, ry = e['radiusM']['x'], e['radiusM']['y']
            if rx <= 0 or ry <= 0:
                continue
            a = math.radians(e.get('yawDeg', 0))
            ca, sa, r = math.cos(a), math.sin(a), max(rx, ry)
            col = lambda v: int((v / size + .5) * GRID)
            for j in range(max(0, col(-e['center']['x'] - r)), min(GRID, col(-e['center']['x'] + r) + 1)):
                for i in range(max(0, col(e['center']['y'] - r)), min(GRID, col(e['center']['y'] + r) + 1)):
                    x = (.5 - (j + .5) / GRID) * size - e['center']['x']
                    y = ((i + .5) / GRID - .5) * size - e['center']['y']
                    if ((x * ca + y * sa) / rx) ** 2 + ((y * ca - x * sa) / ry) ** 2 <= 1:
                        out[j * GRID + i] = cls
    return out


def snow_path(world):
    return os.path.join(HERE, world + '_snow.txt')


def add_snow(mask, world):
    """雪の土地。世界の分類には雪が無い（平地になっている）ので、表と重なる平地だけを雪にする。"""
    path = snow_path(world)
    if not os.path.exists(path):
        return 0
    with open(path, encoding='ascii') as f:
        bits = zlib.decompress(base64.b64decode(f.read()))
    n = 0
    for i, c in enumerate(mask):
        if c == PLAIN and bits[i >> 3] & (128 >> (i & 7)):
            mask[i] = SNOW
            n += 1
    return n


def make_snow(raw, world):
    """Tools/WorldPlan が作る分類（雪あり）から、雪の表を作り直す。"""
    with open(raw, 'rb') as f:
        b = f.read()
    n = int(len(b) ** .5)
    if n * n != len(b):
        raise Fail('正方形の分類ではありません：%s' % raw)
    bits = bytearray(GRID * GRID // 8)
    for y in range(GRID):
        for x in range(GRID):
            if b[(y * n // GRID) * n + x * n // GRID] == SNOW:
                bits[(y * GRID + x) >> 3] |= 128 >> (x & 7)
    text = base64.b64encode(zlib.compress(bytes(bits), 9)).decode()
    with open(snow_path(world), 'w', encoding='ascii', newline='\n') as f:
        f.write('\n'.join(text[i:i + 100] for i in range(0, len(text), 100)) + '\n')


def shown_names():
    """世界の名前 → 画面に出す名前（GameData/towns.json。DEC-364）。"""
    path = os.path.join(ROOT, 'GameData', 'towns.json')
    if not os.path.exists(path):
        raise Fail('町のデータがありません：%s' % path)
    return {t['name']: t['displayName'] for t in load(path).get('towns', []) if t.get('displayName')}


def map_name(name, shown):
    """地図に書く名前。画面に出す名前から、終わりの「城下」を取る（見本の絵で決めた）。"""
    return re.sub('城下$', '', shown.get(name, name)) or name


def make_job(world, folder, title=None):
    """世界のフォルダーから、draw.js へ渡す物を作る。"""
    head = load(os.path.join(folder, 'world.json'))
    size = head.get('sizeM', 0)
    if not size or size <= 0:
        raise Fail('世界の大きさがありません：%s' % folder)
    kind = MAPS.get(world) or {'style': 'south', 'title': (head.get('name') or world) + '全図', 'age': 1.0}
    sketch = load(os.path.join(folder, 'sketch.json'))
    terrain = os.path.join(folder, 'terrain.json')
    ground = load(terrain) if os.path.exists(terrain) else {}
    file = ground.get('terrainMask')
    if file:
        origin = ground.get('noiseOriginM') or {}
        mask = warped(read_mask(os.path.join(folder, file)), size, head.get('seed', 1), (origin.get('x', 0), origin.get('y', 0)))
    else:
        mask = sketch_mask(sketch, size)
    snow = add_snow(mask, world) if kind['style'] == 'world' else 0
    towns = [load(p) for p in sorted(glob.glob(os.path.join(glob.escape(folder), 'towns', '*.json')))]
    at = {t['id']: [t['center']['x'], t['center']['y']] for t in towns}
    shown = shown_names()
    roads_file = os.path.join(folder, 'roads.json')
    roads = load(roads_file).get('connections', []) if os.path.exists(roads_file) else []
    return {
        'style': kind['style'], 'title': title or kind['title'], 'age': kind['age'], 'sizeM': size,
        'towns': [{'id': t['id'], 'name': map_name(t['name'], shown), 'x': t['center']['x'], 'y': t['center']['y'],
                   'castle': '城' in t['name'] or t['id'] in CASTLES} for t in towns],
        'roads': [[at[c['fromTown']]] + [[w['x'], w['y']] for w in c.get('waypoints', [])] + [at[c['toTown']]]
                  for c in roads if c['fromTown'] in at and c['toTown'] in at],
        'rivers': [[[p['x'], p['y']] for p in r['points']] for r in sketch.get('rivers', [])],
        'mask': base64.b64encode(bytes(mask)).decode(),
    }, snow


def find_browser(given=None):
    if given:
        if os.path.exists(given):
            return given
        raise Fail('ブラウザーがありません：%s' % given)
    for key in ('ProgramFiles(x86)', 'ProgramFiles', 'LocalAppData'):
        path = os.path.join(os.environ.get(key) or 'C:\\', 'Microsoft', 'Edge', 'Application', 'msedge.exe')
        if os.path.exists(path):
            return path
    raise Fail('Microsoft Edge がありません（絵を描くのに使います）')


def png(width, height, channels, packed):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, {3: 2, 4: 6}[channels], 0, 0, 0))
            + chunk(b'sRGB', b'\0') + chunk(b'IDAT', packed) + chunk(b'IEND', b''))


def paper_height(width):
    """紙の高さ。4 の倍数にする（素材を圧縮するときの決まり）。"""
    return max(4, round(width * PAPER[1] / PAPER[0] / 4) * 4)


def draw(job, width, layers, browser, font, timeout, work):
    """Edge で描いて、{名前: PNG の中身} と、町や折り目の場所を返す。work は途中の物を置くフォルダー（終わったら消す）。"""
    height = paper_height(width)
    tmp = tempfile.mkdtemp(prefix='tmp_', dir=work)
    try:
        shutil.copy(font, os.path.join(tmp, 'font.ttf'))
        shutil.copy(os.path.join(HERE, 'draw.js'), tmp)
        with open(os.path.join(tmp, 'job.js'), 'w', encoding='utf-8') as f:
            f.write('const JOB=%s;' % json.dumps(dict(job, width=width, height=height, layers=layers), ensure_ascii=False))
        page = os.path.join(tmp, 'page.html')
        with open(page, 'w', encoding='utf-8') as f:
            f.write('<!doctype html><meta charset=utf8><style>@font-face{font-family:Y;src:url(font.ttf)}</style><body>'
                    '<script src=job.js></script><script src=draw.js></script></body>')
        out = os.path.join(tmp, 'dom.txt')
        args = [browser, '--headless=new', '--disable-gpu', '--no-first-run', '--disable-sync', '--allow-file-access-from-files',
                '--disable-extensions', '--disable-component-update', '--disable-background-networking',
                '--user-data-dir=' + os.path.join(tmp, 'edge'), '--timeout=%d' % (timeout * 1000), '--virtual-time-budget=60000',
                '--dump-dom', 'file:///' + page.replace('\\', '/')]
        with open(out, 'wb') as f:
            try:
                proc = subprocess.Popen(args, stdout=f, stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL)
            except OSError as e:
                raise Fail('Edge を動かせません：%s' % e)
            try:
                proc.wait(timeout)
            except subprocess.TimeoutExpired:
                subprocess.run(['taskkill', '/T', '/F', '/PID', str(proc.pid)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                proc.wait()
                raise Fail('%d 秒たっても描き終わりません' % timeout)
        with open(out, encoding='utf-8', errors='replace') as f:
            dom = f.read()
        got = dict(re.findall(r'<pre id="(\w+)">([^<]*)</pre>', dom))
        if 'error' in got:
            raise Fail('描く台本が止まりました：%s' % got['error'])
        if 'done' not in got or any(n not in got for n in layers):
            raise Fail('Edge が絵を返しませんでした（終わりの番号 %s）' % proc.returncode)
        info = json.loads(got['info'].replace('&amp;', '&').replace('&lt;', '<').replace('&gt;', '>'))
        images = {}
        for n in layers:
            channels, packed = 3 if n == 'clean' else 4, base64.b64decode(got[n])
            if len(zlib.decompress(packed)) != (width * channels + 1) * height:
                raise Fail('絵の画素の数が合いません：%s' % n)
            images[n] = png(width, height, channels, packed)
        info.update(width=width, height=height, aspect=round(width / height, 6))
        return images, info
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def make(world, folder, out, width=4096, print_width=4096, title=None, browser=None, font=None, timeout=600):
    if not re.fullmatch(r'[0-9A-Za-z_-]+', world):
        raise Fail('世界 ID に使えない文字があります：%s' % world)
    if not 64 <= width <= 8192 or not (print_width == 0 or 64 <= print_width <= 8192):
        raise Fail('横の画素の数は 64〜8192 です')
    font = font or os.path.join(ROOT, 'ExternalFonts', 'YujiBoku-Regular.ttf')
    if not os.path.exists(font):
        raise Fail('字体がありません：%s' % font)
    browser = find_browser(browser)
    job, snow = make_job(world, folder, title)
    os.makedirs(out, exist_ok=True)
    images, info = draw(job, width, [n for n in LAYERS if n != 'print' or print_width == width], browser, font, timeout, out)
    if print_width and print_width != width:
        images.update(draw(job, print_width, ['print'], browser, font, timeout, out)[0])
    info.update(world=world, title=job['title'], style=job['style'], age=job['age'], worldSizeM=job['sizeM'], snowCells=snow,
                files={n: n + '.png' for n in images})
    # 全部できてから書く。前の結果が混ざらないように、先に消す
    for n in LAYERS:
        path = os.path.join(out, n + '.png')
        if os.path.exists(path):
            os.remove(path)
    for n, data in images.items():
        with open(os.path.join(out, n + '.png'), 'wb') as f:
            f.write(data)
    with open(os.path.join(out, 'info.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump(info, f, ensure_ascii=False, indent=2)
        f.write('\n')
    return info


def main(argv=None):
    p = argparse.ArgumentParser(description='紙の地図を描く')
    p.add_argument('world', help='世界 ID（W1 は南オフェーリア全図、W2 は世界地図）')
    p.add_argument('--world-dir', help='世界のフォルダー。省けば WorldData/<世界 ID>')
    p.add_argument('--out', help='書き出し先。省けば Work/PaperMap/<世界 ID>')
    p.add_argument('--width', type=int, default=4096, help='ゲーム用の横の画素の数')
    p.add_argument('--print-width', type=int, default=4096, help='印刷用の横の画素の数。0 なら作らない')
    p.add_argument('--title', help='巻物に書く題。省けば決まった題')
    p.add_argument('--browser', help='msedge.exe の場所。省けば探す')
    p.add_argument('--font', help='字体。省けば ExternalFonts/YujiBoku-Regular.ttf')
    p.add_argument('--timeout', type=int, default=600, help='描くのを待つ秒数')
    p.add_argument('--make-snow', metavar='RAW', help='雪のある分類（Work/WorldPlan/world_plan_mask.raw）から、雪の表を作り直して終わる')
    a = p.parse_args(argv)
    try:
        if a.make_snow:
            make_snow(a.make_snow, a.world)
            return 0
        info = make(a.world, a.world_dir or os.path.join(ROOT, 'WorldData', a.world), a.out or os.path.join(ROOT, 'Work', 'PaperMap', a.world),
                    a.width, a.print_width, a.title, a.browser, a.font, a.timeout)
    except Fail as e:
        print('失敗：%s' % e)
        return 1
    print('できました：%s・%d×%d・町 %d' % (info['title'], info['width'], info['height'], len(info['towns'])))
    return 0


if __name__ == '__main__':
    sys.exit(main())
