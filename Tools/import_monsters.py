# 原作のモンスター図鑑（利用者が保存したページ。G:\UE\5.8\ミネルバトンサーガ\ の .mhtml）から、
# 敵の種類を GameData/unit_types.json へ取り込む（DEC-178）。
# 図鑑から取り込むのは、名前・HP・お宝（お金と落とす品）と、画像の平均の色だけ。説明文や画像そのものは写さない。
# 経験値・強さ・守り・速さ・毒の重さは、原作の ROM から取り出した ExternalData/original/rom_units.json を使う。
# 使い方：python -I Tools/import_monsters.py <mhtml のあるフォルダー>
# 何度流しても同じ結果になる（mon_ で始まる種類だけを作り直す）。
import email, glob, html, json, os, re, struct, sys, zlib
from email import policy

HP_SCALE = 1.0  # 戦闘で使う HP ＝ 原作の HP（原作は細かい攻撃を何度も当てて倒す。利用者の決定。DEC-178）


# 敵の強さ・守り・速さ・経験値・毒の重さは、原作の ROM から取り出した値（ExternalData/original/rom_units.json。
# Tools/extract_original_rom.py が作る）を使う。DEC-219 の仮の式は使わない。図鑑と ROM が違うときは ROM を正とする。
# 図鑑と ROM で名前の書き方が違う敵は、ここで結び付ける（左が図鑑、右が ROM）。
ROM_NAME = {'ビッグマウス': 'ビックマウス', 'ノスフェラトゥ': 'ノスフェラトウ', 'ガグラム': 'カグラム',
            'ファイアアーマン': 'フィアアーマン', 'アッピルダ': 'アッピルッダ'}


# 図鑑の「お宝」の品の名前 → items.json の id。図鑑の字（漢字・カタカナ）と品物の名前（ひらがな）が違うので結び付ける。
# どの敵が何を落とすかの値は変えない（図鑑のまま）。名前が足りなければ取り込みが KeyError で止まる。
DROP_ITEM_ID = {
    'けむり玉': 'ball_kemuri', 'アダンの実': 'ball_adan', 'クコの水': 'kuko_water', 'サラマンダの皮': 'key_salamander_no_kawa',
    'シルバーメイル': 'eq_silver_mail', 'スウォード': 'eq_sword', 'スレトの爪': 'ball_sureto', 'ボアの種': 'ball_boa',
    'ルビーの杖': 'eq_ruby_tsue', '丸薬': 'potion', '刀': 'eq_katana', '毒消し': 'antidote', '祈りの輪': 'tool_inori_no_wa',
    '聖なるマント': 'eq_seinaru_manto', '鉄の兜': 'eq_tetsu_kabuto', '鉄の剣': 'eq_tetsu_tsurugi', '鋼の剣': 'eq_hagane_tsurugi',
    '鋼の弓': 'eq_hagane_yumi', '鋼の鎧': 'eq_hagane_yoroi', '鍵': 'tool_kagi', '風の笛': 'tool_kaze_no_fue', '魔道のマント': 'eq_madou_manto',
}


def load_rom_units():
    path = 'ExternalData/original/rom_units.json'
    units = json.load(open(path, encoding='utf-8'))['units']
    return {u['name']: u for u in units if not u['companion']}


# 原作の物語の敵は、響きを残してもじった名前の「ゾーンの手下」にする（オマージュ。DEC-230）。左が ROM の名前、右が表示名。
# ラゴンは「封じられる王子」として戦わない。ここに出るのは封印から漏れた影（無敵。受ける被害の倍率 0）。
HOMAGE_NAME = {'ザイラス': 'ザルマ', 'アイーダ': 'アイラ', 'アゴーラ': 'アグーラ', 'エッダ': 'エルダ', 'アラヌス': 'アラナス',
               'デラン': 'デルラン', 'カロン': 'カロンの姿をしたもの', 'ラゴン': 'ラゴンの影'}
INVULNERABLE_NAME = {'ラゴン'}
DEATH_GAZE_NAME = {'デスアイ'}  # 即死の目を持つ敵（図鑑の名前）

# 邪悪の印を付ける敵（表示名。（1）（2）の番号は除く）。魔のもの（悪魔・死霊・骨・作られた魔物）と、ゾーンの手下のボス（DEC-229・230）。
# ボアのたねはこの印のある敵に 3 倍。ラゴンの影は本人ではないので付けない。迷う敵（デスマスター・デスナイト・ノスフェラトゥなど）も付けない。
HOMAGE_POISON = {'ザイラス': 6}  # ザルマ（原作のザイラス）は巨大な毒の爪で王を倒した。ROM の毒は 0 だが、説明書に合わせてランバ（6）
EVIL_NAME = {'ピクセル', 'デスマスク', 'ボーンヘッド', 'ガールデン', 'スケルトン',
             'ザルマ', 'アイラ', 'アグーラ', 'エルダ', 'アラナス', 'デルラン', 'カロンの姿をしたもの'}


# 説明書にある敵の性質（仕様書 05.07.04、説明書の伝承 0 章の (13)）。表示名 → 足す欄。値はすべて【仮】。
# 欄の意味は Source/ElvatonSaga/Public/EvsGameTypes.h の FEvsUnitTypeDef を見る。
# behavior の enemy_chaser は敵が 100m 以内なら動くプログラム（気づく距離 60m の敵が、40m を超えても動けるように）、
# enemy_caster は敵が 40m 以内なら魔法を唱える（待ち時間の間は近い敵を攻撃する）プログラム（behaviors.json）。
# フレイア（表示名フレイヤ）の魔法は、原作に合わせてザン（DEC-442）。
MONSTER_TRAITS = {
    'ラドック': {'walkSpeedScale': 1.4},
    'モルタロ': {'walkSpeedScale': 0.7, 'intervalScale': 0.8},
    'サイクロプス': {'intervalScale': 2.0, 'dealtDamageScale': 1.8},
    'アイスナイト': {'aggroM': 60, 'aggroKeepScale': 1.5, 'behavior': 'enemy_chaser'},
    'ガールデン': {'leashM': 20},
    'サンドマン': {'hiddenRevealM': 5},
    'サンドワーム': {'hiddenRevealM': 2},
    'トリフィド': {'stationary': True},
    'ビッグマウス': {'stillAggroScale': 0.5},
    'アイアンフィスト': {'defenseEffectScale': 0.5},
    'ロックマン': {'backDamageScale': 1.5},
    'ボーンヘッド': {'soundRangeM': 8},
    # デスアイの分裂した目の弾（利用者の決定 2026-12-05。即死の目は残す）。9m まで届き、攻撃力は体当たりの半分【仮】。間隔は体当たりと同じ。
    'デスアイ': {'eyeShotRangeM': 9, 'eyeShotDamageScale': 0.5},
    'イルガルーン': {'packMin': 8, 'packMax': 12},
    'ロック': {'spells': ['flare'], 'behavior': 'enemy_caster'},
    'フレイア': {'spells': ['zan'], 'spellStartM': 6, 'behavior': 'enemy_caster'},
}


# ボスの魔法（DEC-442）。番号付きの名前があるので、種類の id で引く。原作で魔法を使わないボスは、ここに書かない。
# enemy_caster は、待ち時間の間は近い敵へ体当たりする（毒の爪も）。
# アグーラだけは、傷を負うまで撃たない enemy_provoked_caster。とても遅く、攻撃は 0 なので体当たりをしない。
# 撃ち始める条件・speedM・spellAttack・spellIntervalSec は【仮】。値の決め方は 仕様書/実装仕様/手引き/48_ボスの魔法.md。
# 章の敵（光の番人・ゾーン）は、この台本の対象外。GameData/unit_types.json に直に書いてある。
BOSS_SPELLS = {
    'mon_r044': {'spells': ['zan'], 'behavior': 'enemy_caster'},           # ザルマ
    'mon_r092': {'spells': ['thunder'], 'behavior': 'enemy_caster'},       # エルダ
    'mon_r094': {'spells': ['meta_thunder'], 'behavior': 'enemy_caster'},  # アラナス
    'mon_r099': {'spells': ['meta_thunder'], 'behavior': 'enemy_caster'},  # デルラン（4）
    'mon_r100': {'spells': ['meta_thunder'], 'behavior': 'enemy_provoked_caster', 'speedM': 0.6, 'spellAttack': 300, 'spellIntervalSec': 5},  # アグーラ
    'mon_r102': {'spells': ['meta_flare'], 'behavior': 'enemy_caster'},    # アイラ
    'mon_boss_sea_serpent': {'spells': ['meta_flare'], 'behavior': 'enemy_caster'},  # シーサーペント
}


def set_boss_spells(t):
    t.update(BOSS_SPELLS.get(t['id'], {}))


def apply_traits(data):
    names = set()
    for t in data['types']:
        if t['id'].startswith('mon_') and t['name'] in MONSTER_TRAITS:
            t.update(MONSTER_TRAITS[t['name']])
            names.add(t['name'])
    missing = set(MONSTER_TRAITS) - names
    if missing:
        sys.exit('敵の性質を付けられない敵（名前が見つからない）：%s' % '・'.join(sorted(missing)))


# 専用のモデルを持つ敵（DEC-391・DEC-416）：種類 → 素材の場所、大きさ 1 での高さ（m）、（あれば）大きさ。無い敵は仮の形で描く。
# 実物の大きさで作ったモデルは、大きさを 1 にする（強さから決めた仮の形の大きさを重ねない）。
# 一覧は Tools/monster_models.json。1 体足したら `python Tools/import_monsters.py --models` で unit_types.json へ写す
MODELS = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'monster_models.json'), encoding='utf-8'))


def set_model(t):
    m = MODELS[t['id']]
    t['visualModel'], t['visualModelHeightM'] = m[:2]
    if len(m) > 2:
        t['visualScale'] = m[2]


# 中ボスは、縦・横・高さとも元の 3 倍で出す（利用者の指示 2026-12-23。DEC-423・426）。体の半径（当たり・押し合い）も同じだけ広げる。
# 種類 → 元の visualScale、元の radiusM。ゾーンの手下のボス、イド、灯台のシーサーペント。
BOSS_SIZE = 3
BOSS_BASE = {
    'mon_r010': (1.53, .61), 'mon_r044': (1.0, .5), 'mon_r092': (1.49, .6), 'mon_r094': (1.0, .6),
    'mon_r095': (1.45, .58), 'mon_r096': (1.0, .58), 'mon_r097': (1.0, .6), 'mon_r098': (1.0, .6), 'mon_r099': (1.0, .61),
    'mon_r100': (1.0, .63), 'mon_r101': (1.51, .6), 'mon_r102': (1.0, .55), 'mon_boss_sea_serpent': (1.7, .7),
    'mon_boss_star_giant': (1.0, .63),  # 星の落ちた穴（DEC-485）
}


def set_boss_size(t):
    if t['id'] in BOSS_BASE:
        scale, radius = BOSS_BASE[t['id']]
        t['visualScale'], t['radiusM'] = round(scale * BOSS_SIZE, 2), round(radius * BOSS_SIZE, 2)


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
    rom = load_rom_units()
    hps = [int(m['HP']) for m in monsters]
    lo, hi = min(hps), max(hps)
    for n, m in enumerate(monsters, start=1):
        u = rom.get(ROM_NAME.get(m['name'], m['name']))
        if u is None:
            sys.exit('原作の ROM の表に無い敵：%s（ROM_NAME で結び付ける）' % m['name'])
        hp = int(m['HP'])
        if hp != u['hp']:
            sys.exit('図鑑と ROM で体力が違う：%s 図鑑 %d・ROM %d' % (m['name'], hp, u['hp']))
        exp = u['exp']  # 図鑑と違う敵がある（グリュフォン・トリフィドG・ゴア）。ROM を正とする
        treasure = m.get('お宝', '')
        gold = re.match(r'(\d+)', treasure)  # お金は ROM の表に無いので図鑑の値
        drop = treasure.split('／')[1] if '／' in treasure else (treasure.split('・')[1] if '・' in treasure else '')
        size = 0.8 + 0.8 * (hp - lo) / max(1, hi - lo)
        data['types'].append({
            'id': 'mon_%03d' % n,
            'name': m['name'],
            'team': 'Enemy',
            'maxHp': round(hp * HP_SCALE),
            'attack': u['strength'],
            'defense': u['defense'],
            'agility': u['agility'],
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
            **({'dropItemId': DROP_ITEM_ID[drop]} if drop else {}),
            'poisonLevel': u['poisonLevel'],  # 図鑑と違う敵がある（ウルブィ・ズダルード・デスレディ）。ROM を正とする
            'bookNo': n,
            'visualShape': SHAPES[(n - 1) % len(SHAPES)],
            'visualColor': {'r': (m['color'] or [0.6, 0.6, 0.6])[0], 'g': (m['color'] or [0.6, 0.6, 0.6])[1], 'b': (m['color'] or [0.6, 0.6, 0.6])[2], 'a': 1.0},
            'visualScale': round(size, 2),
        })
    # デスアイは即死の目を持つ（目が光って 2 秒後に、正面 10m の相手が即死する。説明書の伝承 0 章の (2)）。
    for t in data['types']:
        if t['name'] in DEATH_GAZE_NAME:
            t['deathGaze'] = True
        # エレメンタルだけの特殊攻撃、荷電粒子砲（DEC-421）。
        if t['name'] == 'エレメンタル':
            t['particleBeam'] = True
    # 図鑑に無い敵（原作の ROM の能力の表にだけある。ボスや物語の敵を含む）を、mon_r<行> として足す。
    # 図鑑の番号は 0。お金は ROM に無いので、図鑑の「経験値ごとのお金」の段階（同じ経験値なら同じお金）を当てはめる【仮】。
    # 体力 0 の行（戦う相手ではない）は除く。同じ名前が複数あるときは（2）（3）…を付ける。見た目の色は仮の灰色。
    in_book = {ROM_NAME.get(m['name'], m['name']) for m in monsters}
    steps = sorted({(t['originalExp'], t['goldReward']) for t in data['types'] if t['id'].startswith('mon_')})
    extra = [u for u in json.load(open('ExternalData/original/rom_units.json', encoding='utf-8'))['units']
             if not u['companion'] and u['name'] not in in_book and u['hp'] > 0]
    seen = {}
    for k, u in enumerate(extra):
        seen[u['name']] = seen.get(u['name'], 0) + 1
        dup = sum(1 for x in extra if x['name'] == u['name']) > 1
        name = HOMAGE_NAME.get(u['name'], u['name']) + ('（%d）' % seen[u['name']] if dup else '')
        gold = max([g for e, g in steps if e <= u['exp']], default=0) if u['exp'] > 0 else 0
        size = min(1.8, 0.8 + 0.8 * (u['hp'] - lo) / max(1, hi - lo))
        entry = {
            'id': 'mon_r%03d' % u['row'], 'name': name, 'team': 'Enemy',
            'maxHp': u['hp'], 'attack': u['strength'], 'defense': u['defense'], 'agility': u['agility'],
            'rangeM': 1.4, 'intervalSec': 1.3, 'speedM': 3.8, 'radiusM': round(0.4 * size, 2), 'aggroM': 35,
            'expReward': u['exp'], 'goldReward': gold, 'behavior': 'enemy_default',
            'originalHp': u['hp'], 'originalExp': u['exp'], 'dropItem': '', 'poisonLevel': u['poisonLevel'],
            'bookNo': 0, 'visualShape': SHAPES[k % len(SHAPES)],
            'visualColor': {'r': 0.55, 'g': 0.5, 'b': 0.6, 'a': 1.0}, 'visualScale': round(size, 2),
        }
        if u['name'] in HOMAGE_POISON:
            entry['poisonLevel'] = HOMAGE_POISON[u['name']]  # 毒の爪（説明書。利用者の決定 2026-12-05。DEC-236）
        if u['name'] in INVULNERABLE_NAME:
            entry['damageTakenScale'] = 0  # 影は攻撃が効かない（けむりだまだけ通る。DEC-230）
            entry['visualColor'] = {'r': 0.07, 'g': 0.05, 'b': 0.06, 'a': 1.0}  # 黒を基調にした外套の影（DEC-230。仮の見た目の色）
        data['types'].append(entry)
    for t in data['types']:
        if t['id'].startswith('mon_') and re.sub(r'（\d+）$', '', t['name']) in EVIL_NAME:
            t['evil'] = True  # 邪悪の印（DEC-229・230）
        if t['id'] in MODELS:
            set_model(t)
        set_boss_size(t)
    apply_traits(data)  # 説明書にある敵の性質（仕様書 05.07.04）
    for t in data['types']:
        set_boss_spells(t)  # ボスの魔法（DEC-442）
    # 表示名（DEC-424）。上の表と性質は原作の名前で引くので、最後に付け替える。一覧は Tools/monster_names.json。
    names = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'monster_names.json'), encoding='utf-8'))
    for t in data['types']:
        t['name'] = names.get(t['id'], t['name'])
    open(path, 'w', encoding='utf-8', newline='\n').write(json.dumps(data, ensure_ascii=False, indent=2) + '\n')
    print('取り込んだ敵の種類', len(monsters), '色を読めた', sum(1 for m in monsters if m['color']), '図鑑に無い敵', len(extra))


def apply_models():
    """専用のモデルの場所と高さ、中ボスの大きさだけを unit_types.json へ写す。ほかの値は変えない。"""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'GameData', 'unit_types.json')
    data = json.load(open(path, encoding='utf-8'))
    found = set()
    for t in next(v for v in data.values() if isinstance(v, list)):
        if t['id'] in MODELS:
            set_model(t)
            found.add(t['id'])
        set_boss_size(t)
    assert found == set(MODELS), sorted(set(MODELS) - found)
    open(path, 'w', encoding='utf-8', newline='\n').write(json.dumps(data, ensure_ascii=False, indent=2) + '\n')
    print('専用のモデルを持つ敵', len(found))


if __name__ == '__main__':
    apply_models() if '--models' in sys.argv else main()
