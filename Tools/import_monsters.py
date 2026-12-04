# 原作のモンスター図鑑（利用者が保存したページ。G:\UE\5.8\ミネルバトンサーガ\ の .mhtml）から、
# 敵の種類を GameData/unit_types.json へ取り込む（DEC-178）。
# 取り込むのは事実のデータ（名前・HP・EXP・お宝・毒の強さ）と、画像の平均の色だけ。説明文や画像そのものは写さない。
# 使い方：python -I Tools/import_monsters.py <mhtml のあるフォルダー>
# 何度流しても同じ結果になる（mon_ で始まる種類だけを作り直す）。
import email, glob, html, json, re, struct, sys, zlib
from email import policy

HP_SCALE = 1.0  # 戦闘で使う HP ＝ 原作の HP（原作は細かい攻撃を何度も当てて倒す。利用者の決定。DEC-178）


# 【仮】敵の攻撃・守り・速さ（DEC-219）。原作の値の資料が無いので、原作の体力と経験値から決める。
# 序盤の敵（体力 400・経験値 1）はレベル 0 の主人公（守り 51 ほど）に 1 回 30 ほどの被害を出す。資料が見つかれば入れ替える。
def enemy_attack(hp, exp):
    return round(30 + hp * 0.04 + exp * 1.5)


def enemy_defense(hp, exp):
    return round(hp * 0.01 + exp * 0.5)


def enemy_agility(hp, exp):
    return min(150, round(20 + exp * 0.5))
SHAPES = ['Cube', 'Sphere', 'Cylinder', 'Cone']


def png_mean_color(data):
    """PNG の平均の色（背景らしい角の色は除く）。読めなければ None。標準の部品だけで読む。"""
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        return None
    pos, idat, plte, trns = 8, b'', None, None
    w = h = depth = ctype = 0
    while pos < len(data):
        n = struct.unpack('>I', data[pos:pos + 4])[0]
        kind = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + n]
        if kind == b'IHDR':
            w, h, depth, ctype = struct.unpack('>IIBB', body[:10])
        elif kind == b'PLTE':
            plte = [tuple(body[i:i + 3]) for i in range(0, len(body), 3)]
        elif kind == b'tRNS':
            trns = body
        elif kind == b'IDAT':
            idat += body
        pos += 12 + n
    if depth != 8 or ctype not in (2, 3, 6):
        return None
    bpp = {2: 3, 3: 1, 6: 4}[ctype]
    raw = zlib.decompress(idat)
    stride = w * bpp
    rows, prev, i = [], bytearray(stride), 0
    for _ in range(h):
        f = raw[i]; line = bytearray(raw[i + 1:i + 1 + stride]); i += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            b = prev[x]; c = prev[x - bpp] if x >= bpp else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c; pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line); prev = line

    def px(line, x):
        if ctype == 3:
            k = line[x]; r, g, b = plte[k]
            alpha = trns[k] if trns and k < len(trns) else 255
            return r, g, b, alpha
        if ctype == 2:
            return line[x * 3], line[x * 3 + 1], line[x * 3 + 2], 255
        return line[x * 4], line[x * 4 + 1], line[x * 4 + 2], line[x * 4 + 3]
    corner = px(rows[0], 0)[:3]
    sr = sg = sb = cnt = 0
    for y in range(0, h, 2):
        for x in range(0, w, 2):
            r, g, b, a = px(rows[y], x)
            if a < 128 or (abs(r - corner[0]) + abs(g - corner[1]) + abs(b - corner[2])) < 24:
                continue  # 背景（角の色）と透明な所
            if max(r, g, b) < 48 or min(r, g, b) > 230:
                continue  # 黒い背景・輪郭と、白い背景は数えない
            sr += r; sg += g; sb += b; cnt += 1
    if cnt == 0:
        return None
    return [round(sr / cnt / 255, 3), round(sg / cnt / 255, 3), round(sb / cnt / 255, 3)]


def read_monsters(folder):
    out = []
    for f in sorted(glob.glob(folder + '/*モンスター図鑑*.mhtml')):
        msg = email.message_from_binary_file(open(f, 'rb'), policy=policy.default)
        page = [p for p in msg.walk() if p.get_content_type() == 'text/html'][0].get_payload(decode=True).decode('utf-8')
        images = {p['Content-Location']: p.get_payload(decode=True) for p in msg.walk() if p.get_content_maintype() == 'image'}
        for t in re.findall(r'<table.*?</table>', page, re.S):
            toks = [x for x in (html.unescape(s).strip() for s in re.split(r'<[^>]+>', t)) if x]
            if 'HP' not in toks:
                continue
            d = {'name': toks[0]}
            for k in ('HP', 'EXP', 'お宝', '毒Lv'):
                if k in toks:
                    i = toks.index(k)
                    d[k] = toks[i + 1] if i + 1 < len(toks) else ''
            if d.get('HP', '0') in ('0', ''):
                continue  # 各ページの見本の空の行
            m = re.search(r'<img[^>]+src="([^"]+)"', t)
            src = m.group(1) if m else ''
            d['color'] = png_mean_color(images.get(src, b'')) if src in images else None
            out.append(d)
    return out


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else 'G:/UE/5.8/ミネルバトンサーガ'
    monsters = read_monsters(folder)
    path = 'GameData/unit_types.json'
    data = json.load(open(path, encoding='utf-8'))
    data['types'] = [t for t in data['types'] if not t['id'].startswith('mon_')]
    hps = [int(m['HP']) for m in monsters]
    lo, hi = min(hps), max(hps)
    for n, m in enumerate(monsters, start=1):
        hp = int(m['HP'])
        exp = int(m['EXP']) if m['EXP'].isdigit() else 0
        treasure = m.get('お宝', '')
        gold = re.match(r'(\d+)', treasure)
        drop = treasure.split('／')[1] if '／' in treasure else (treasure.split('・')[1] if '・' in treasure else '')
        poison = re.search(r'Lv(\d+)', m.get('毒Lv', ''))
        size = 0.8 + 0.8 * (hp - lo) / max(1, hi - lo)
        data['types'].append({
            'id': 'mon_%03d' % n,
            'name': m['name'],
            'team': 'Enemy',
            'maxHp': round(hp * HP_SCALE),
            'attack': enemy_attack(hp, exp),     # 【暫定】原作の資料に無い（DEC-219）
            'defense': enemy_defense(hp, exp),   # 【暫定】同上
            'agility': enemy_agility(hp, exp),   # 【暫定】同上
            'rangeM': 1.4,
            'intervalSec': 1.3,
            'speedM': 3.8,
            'radiusM': round(0.4 * size, 2),
            'aggroM': 35,
            'expReward': exp,
            'goldReward': int(gold.group(1)) if gold else 0,
            'behavior': 'enemy_default',
            'originalHp': hp,
            'originalExp': exp,
            'dropItem': drop,
            'poisonLevel': int(poison.group(1)) if poison else 0,
            'bookNo': n,
            'visualShape': SHAPES[(n - 1) % len(SHAPES)],
            'visualColor': {'r': (m['color'] or [0.6, 0.6, 0.6])[0], 'g': (m['color'] or [0.6, 0.6, 0.6])[1], 'b': (m['color'] or [0.6, 0.6, 0.6])[2], 'a': 1.0},
            'visualScale': round(size, 2),
        })
    open(path, 'w', encoding='utf-8', newline='\n').write(json.dumps(data, ensure_ascii=False, indent=2) + '\n')
    print('取り込んだ敵の種類', len(monsters), '色を読めた', sum(1 for m in monsters if m['color']))


if __name__ == '__main__':
    main()
