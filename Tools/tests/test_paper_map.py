# 紙の地図の台本（Tools/PaperMap/make.py）の試験。python -X utf8 -m unittest discover -s Tools/tests -p test_paper_map.py
# 画面は使わない。絵を描く試験は Edge と字体があるときだけ流す（無ければ飛ばしたと出る）。
import base64, importlib.util, json, os, re, struct, tempfile, unittest, zlib
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOL = os.path.join(ROOT, 'Tools', 'PaperMap')
WORK = os.path.join(ROOT, 'Work', 'PaperMapTest')
spec = importlib.util.spec_from_file_location('paper_map_make', os.path.join(TOOL, 'make.py'))
make = importlib.util.module_from_spec(spec)
spec.loader.exec_module(make)
FONT = os.environ.get('EVS_PAPER_MAP_FONT') or os.path.join(ROOT, 'ExternalFonts', 'YujiBoku-Regular.ttf')


def write(path, value):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        json.dump(value, f, ensure_ascii=False)


def town(i, name, x, y):
    return {'id': 'TWN-%06d' % i, 'name': name, 'center': {'x': x, 'y': y}}


def small_world(folder, mask=None):
    """町 3 つ・道 1 本・川 1 本・山と森の小さい世界。"""
    write(os.path.join(folder, 'world.json'), {'worldId': 'X', 'name': '試し', 'sizeM': 4032})
    write(os.path.join(folder, 'sketch.json'), {
        'mountains': [{'center': {'x': 1000, 'y': 0}, 'radiusM': {'x': 300, 'y': 900}, 'yawDeg': 0}],
        'forests': [{'center': {'x': -1000, 'y': 500}, 'radiusM': {'x': 400, 'y': 400}}],
        'rivers': [{'points': [{'x': 1500, 'y': -1500}, {'x': 0, 'y': -500}, {'x': -1500, 'y': -1500}]}]})
    for t in (town(1, 'ラゴン城', 500, 500), town(2, 'サイナス城下', -500, 0), town(3, 'ミレト', 0, 1000)):
        write(os.path.join(folder, 'towns', t['id'] + '.json'), t)
    write(os.path.join(folder, 'roads.json'), {'connections': [
        {'fromTown': 'TWN-000001', 'toTown': 'TWN-000002', 'waypoints': [{'x': 0, 'y': 300}]},
        {'fromTown': 'TWN-000001', 'toTown': 'TWN-999999'}]})
    if mask is not None:
        with open(os.path.join(folder, 'terrain_mask.evsmask'), 'wb') as f:
            f.write(mask)
        write(os.path.join(folder, 'terrain.json'), {'terrainMask': 'terrain_mask.evsmask'})


class Temp(unittest.TestCase):
    def setUp(self):
        os.makedirs(WORK, exist_ok=True)
        t = tempfile.TemporaryDirectory(dir=WORK)
        self.addCleanup(t.cleanup)
        self.dir = t.name


class Data(Temp):
    def test_mask_is_read_north_up_and_enlarged(self):
        p = os.path.join(self.dir, 'm')
        with open(p, 'wb') as f:
            f.write(b'EVSMASK1' + struct.pack('<II', 2, 2) + bytes([1, 4, 5, 3]))
        m, n = make.read_mask(p), make.GRID
        self.assertEqual(len(m), n * n)
        self.assertEqual([m[0], m[n - 1], m[n * (n - 1)], m[-1]], [1, 4, 5, 3])

    def test_broken_mask_is_refused(self):
        for data in (b'', b'EVSMASK1', b'EVSMASK1' + struct.pack('<II', 2, 2) + b'123', b'OTHER__1' + struct.pack('<II', 1, 1) + b'1'):
            p = os.path.join(self.dir, 'm')
            with open(p, 'wb') as f:
                f.write(data)
            with self.assertRaises(make.Fail):
                make.read_mask(p)

    def test_world_without_mask_uses_mountains_and_forests(self):
        small_world(self.dir)
        job, snow = make.make_job('T9', self.dir)
        m, n = base64.b64decode(job['mask']), make.GRID
        at = lambda x, y: m[int((.5 - x / 4032) * n) * n + int((.5 + y / 4032) * n)]
        self.assertEqual([at(1000, 0), at(1000, 800), at(1400, 0), at(-1000, 500), at(0, 0)],
                         [make.MOUNTAIN, make.MOUNTAIN, make.PLAIN, make.FOREST, make.PLAIN])
        self.assertEqual((job['style'], job['title'], snow), ('south', '試し全図', 0))

    def test_town_names_castles_and_roads(self):
        small_world(self.dir)
        job, _ = make.make_job('W1', self.dir)
        self.assertEqual([t['name'] for t in job['towns']], ['アルデラ', 'サイナス', 'ミレト'])
        self.assertEqual([t['castle'] for t in job['towns']], [True, True, False])
        self.assertEqual(job['roads'], [[[500, 500], [0, 300], [-500, 0]]])   # 相手の町が無い道は描かない
        self.assertEqual(job['title'], '南オフェーリア全図')

    def test_south_map_never_mentions_the_north(self):
        small_world(self.dir)
        job, _ = make.make_job('W1', self.dir)
        del job['mask']
        self.assertNotIn('北オフェーリア', json.dumps(job, ensure_ascii=False))
        self.assertEqual(make.MAPS['W1']['style'], 'south')

    def test_snow_is_added_only_on_plains_of_the_world_map(self):
        n = make.GRID * make.GRID
        plain = bytearray([make.PLAIN]) * n
        cells = make.add_snow(plain, 'W2')
        self.assertEqual(cells, plain.count(make.SNOW))
        self.assertGreater(cells, 20000)
        sea = bytearray(n)
        self.assertEqual(make.add_snow(sea, 'W2'), 0)
        self.assertEqual(make.add_snow(bytearray([make.PLAIN]) * n, 'W1'), 0)

    def test_snow_table_round_trip(self):
        n = make.GRID
        raw = bytearray([make.PLAIN]) * (n * n)
        raw[5], raw[n * n - 1] = make.SNOW, make.SNOW
        src = os.path.join(self.dir, 'raw')
        with open(src, 'wb') as f:
            f.write(raw)
        with mock.patch.object(make, 'HERE', self.dir):
            make.make_snow(src, 'Q')
            got = bytearray([make.PLAIN]) * (n * n)
            self.assertEqual(make.add_snow(got, 'Q'), 2)
        self.assertEqual(got, raw)


class Rules(unittest.TestCase):
    def test_height_is_a_multiple_of_four(self):
        for w in (64, 300, 1024, 2400, 4096, 8192):
            h = make.paper_height(w)
            self.assertEqual(h % 4, 0)
            self.assertLessEqual(abs(h - w * make.PAPER[1] / make.PAPER[0]), 2)
        self.assertEqual(make.paper_height(4096), 2896)

    def test_png_can_be_read_back(self):
        raw = b'\0' + bytes(range(12))
        p = make.png(4, 1, 3, zlib.compress(raw))
        self.assertTrue(p.startswith(b'\x89PNG'))
        self.assertEqual(struct.unpack('>II', p[16:24]), (4, 1))
        for name in (b'IHDR', b'IDAT', b'IEND'):
            i = p.index(name)
            n = struct.unpack('>I', p[i - 4:i])[0]
            self.assertEqual(struct.unpack('>I', p[i + 4 + n:i + 8 + n])[0], zlib.crc32(p[i:i + 4 + n]))

    def test_script_and_material_use_the_same_numbers(self):
        """重ねる式は draw.js の compose と C++ の材質の 2 か所にある。使う数が同じか。"""
        with open(os.path.join(TOOL, 'draw.js'), encoding='utf-8') as f:
            js = f.read()
        with open(os.path.join(ROOT, 'Source', 'EvsWorldEditor', 'Private', 'EvsPaperMapMaterial.cpp'), encoding='utf-8') as f:
            cpp = f.read()
        cpp = ''.join(re.findall(r'"([^"\n]*)\\n"', cpp[cpp.index('EvsPaperMapCode'):]))
        body = js[js.index('function compose('):js.index('function layers(')]
        num = lambda s: float(s)
        pairs = [   # draw.js の書き方、C++ の書き方。かっこの中の数を比べる
            (js, r'GAIN\s*=\s*([\d.]+)', r'Relief\.bbb \* ([\d.]+)'),
            (js, r'\(JOB\.age-([\d.]+)\)/([\d.]+)', r'\(Age - ([\d.]+)\) / ([\d.]+)'),
            (body, r'\*([\d.]+)\+c\[k\+1\]\*([\d.]+)\+c\[k\+2\]\*([\d.]+)', r'dot\(c, float3\(([\d.]+), ([\d.]+), ([\d.]+)\)\)'),
            (body, r'q=\[([\d.]+),([\d.]+),([\d.]+)\]', r'gray \* float3\(([\d.]+), ([\d.]+), ([\d.]+)\)'),
            (body, r',([\d.]+)\*T\)\*f', r'\), ([\d.]+) \* t\)'),
            (body, r'mix\(1,m,([\d.]+)\+([\d.]+)\*T\)', r'float3\(([\d.]+) \+ ([\d.]+) \* t, 1\.0,'),
            (body, r'mix\(1,m,([\d.]+)-([\d.]+)\*T\)', r', ([\d.]+) - ([\d.]+) \* t\)'),
            (js, r'TINT=\[1-([\d.]+)\*JOB\.age,1-([\d.]+)\*JOB\.age,1-([\d.]+)\*JOB\.age\]', r'1\.0 - float3\(([\d.]+), ([\d.]+), ([\d.]+)\) \* Age'),
            (body, r'Math\.max\(([\d.]+),1-nx', r'max\(([\d.]+), 1\.0 - dot\(n, n\)\)'),
        ]
        for text, a, b in pairs:
            x, y = re.search(a, text), re.search(b, cpp)
            self.assertTrue(x, a)
            self.assertTrue(y, b)
            self.assertEqual([num(v) for v in x.groups()], [num(v) for v in y.groups()], a)
        with open(os.path.join(ROOT, 'Source', 'EvsWorldEditor', 'Private', 'EvsPaperMapBake.cpp'), encoding='utf-8') as f:
            light = re.search(r'FLinearColor\((-?[\d.]+)f, (-?[\d.]+)f, ([\d.]+)f, 0\.f\)', f.read())
        self.assertEqual([num(v) for v in light.groups()], [num(v) for v in re.search(r'LIGHT\s*=\s*\[(-?[\d.]+),(-?[\d.]+),([\d.]+)\]', js).groups()])


class Failures(Temp):
    def run_make(self, **kw):
        small_world(os.path.join(self.dir, 'w'))
        return make.make('T9', os.path.join(self.dir, 'w'), os.path.join(self.dir, 'o'), width=64, print_width=0, **kw)

    def test_reason_is_given_when_something_is_missing(self):
        font = os.path.join(self.dir, 'f.ttf')
        with open(font, 'wb') as f:
            f.write(b'x')
        for word, kw in (('字体', {'font': os.path.join(self.dir, 'no.ttf')}), ('ブラウザー', {'font': font, 'browser': os.path.join(self.dir, 'no.exe')}),
                         ('Edge を動かせません', {'font': font, 'browser': font})):
            with self.assertRaisesRegex(make.Fail, word):
                self.run_make(**kw)
        self.assertEqual(os.listdir(os.path.join(self.dir, 'o')), [])     # 途中の物も絵も残さない

    def test_bad_world_or_size_is_refused(self):
        with self.assertRaisesRegex(make.Fail, '世界 ID'):
            make.make('../x', self.dir, self.dir)
        with self.assertRaisesRegex(make.Fail, '横の画素'):
            make.make('W1', self.dir, self.dir, width=10)
        with self.assertRaisesRegex(make.Fail, '読めません'):
            make.make_job('W1', os.path.join(self.dir, 'nothing'))


def can_draw():
    try:
        make.find_browser()
    except make.Fail:
        return False
    return os.path.exists(FONT)


@unittest.skipUnless(can_draw(), 'Edge か字体が無い')
class Draw(Temp):
    def test_small_map_in_both_styles(self):
        for style, folds in (('W1', (3, 1)), ('W2', (2, 2))):
            with self.subTest(style):
                world, out = os.path.join(self.dir, style), os.path.join(self.dir, 'o' + style)
                small_world(world)
                info = make.make(style, world, out, width=480, print_width=480, font=FONT, timeout=120)
                self.assertEqual((len(info['foldsV']), len(info['foldsH'])), folds)
                self.assertEqual(sorted(os.listdir(out)), ['clean.png', 'info.json', 'print.png', 'relief.png', 'stain.png'])
                self.assertEqual({t['name'] for t in info['towns']}, {'アルデラ', 'サイナス', 'ミレト'})
                u0, v0, u1, v1 = info['mapRect']
                self.assertTrue(0 < u0 < u1 < 1 and 0 < v0 < v1 < 1)
                for t in info['towns']:
                    self.assertTrue(u0 < t['x'] < u1 and v0 < t['y'] < v1)
                for n in ('clean', 'stain', 'relief', 'print'):
                    with open(os.path.join(out, n + '.png'), 'rb') as f:
                        self.assertEqual(struct.unpack('>II', f.read(24)[16:]), (480, 340))


if __name__ == '__main__':
    unittest.main()
