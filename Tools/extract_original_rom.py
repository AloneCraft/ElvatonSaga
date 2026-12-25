# 原作（ファミコン版『ミネルバトンサーガ ラゴンの復活』）の ROM から、事実のデータ（名前と数値）だけを取り出し、
# ExternalData/original/ の JSON に書く。ROM は読むだけで、動かさない・書き換えない。ROM そのものはプロジェクトに入れない。
# 取り出した JSON も、Git と配布物には入れない（DEC-455。.gitignore で外し、書き出しの検査が混入を失敗にする）。
# 使い方：python -I Tools/extract_original_rom.py <ROM のパス>
# 対象の ROM：改造されていない元の形（iNES の見出し、マッパー 80）。指紋（SHA1）が違えば止まる。
# 表の場所と意味は、命令を読み解いて確かめた（仕様書/実装仕様/原作の資料.md の「原作の ROM」）。
import hashlib, json, os, sys

EXPECTED_SHA1 = '10fb4589aab0f9f5ea04ba0ffe089ed2e2c2855c'
OUT_DIR = os.path.join(os.path.dirname(__file__), '..', 'ExternalData', 'original')

# 文字の絵（CHR の最後のページ）から読み取った、番号と文字の対応
ROWS = {
    0x80: '0123456789:!?ー↓→',
    0x90: 'あいうえおかきくけこさしすせそた',
    0xA0: 'ちつてとなにぬねのはひふへほまみ',
    0xB0: 'むめもやゆよらりるれろわんをゃゅ',
    0xC0: 'ょっ゛゜。ァィェォュッアイウエオ',
    0xD0: 'カキクケコサシスセソタテトナニヌ',
    0xE0: 'ネノハヒフホマムメモユラルレロワ',
    0xF0: 'ンGHMP＠ミチぇ×',
}
CODE = {base + i: c for base, s in ROWS.items() for i, c in enumerate(s)}
DAKU = dict(zip('かきくけこさしすせそたちつてとはひふへほカキクケコサシスセソタテトハヒフヘホウ',
                'がぎぐげござじずぜぞだぢづでどばびぶべぼガギグゲゴザジズゼゾダデドバビブベボヴ'))
HANDAKU = dict(zip('はひふへほハヒフヘホ', 'ぱぴぷぺぽパピプペポ'))
POISON_NAMES_NOTE = '原作の画面では、毒の欄（4 文字の幅）を空白で埋めずに書くため、ミニサコ（3）から軽くなったレクト（2）は「レクトコ」と見える'


class Rom:
    def __init__(self, path):
        data = open(path, 'rb').read()
        sha1 = hashlib.sha1(data).hexdigest()
        if sha1 != EXPECTED_SHA1:
            sys.exit('ROM の指紋が違う（%s）。改造されていない元の形の ROM を渡す' % sha1)
        self.sha1 = sha1
        self.prg = data[16:16 + 0x20000]  # 8KB の区画 × 16

    def bank(self, n):
        return self.prg[n * 0x2000:(n + 1) * 0x2000]


class Text:
    """区画 9（CPU の $8000 に置かれる）の文字列。1〜127 は辞書（$8DDD 下位・$8F13 上位）で入れ子に展開する（命令 $9E06）。"""

    def __init__(self, rom):
        self.b9 = rom.bank(9)

    def raw(self, addr):
        return self.b9[addr - 0x8000:].split(b'\x00')[0]

    def chars(self, bs, depth=0):
        out = []
        for x in bs:
            if x < 0x80:
                a = self.b9[0xDDD + x] | self.b9[0xF13 + x] << 8
                out += self.chars(self.raw(a), depth + 1) if depth < 8 and 0x8000 <= a < 0xA000 else []
            elif x >= 0xFA:
                continue  # 改行などの印
            else:
                out.append(CODE.get(x, '?'))
        return out

    def at(self, addr, name=False):
        cs = self.chars(self.raw(addr))
        if name:
            cs = [c for c in cs if c != '0']  # 名前の中の 0x80 は折り返しの印
        s = ''
        for c in cs:
            if c == '゛' and s and s[-1] in DAKU:
                s = s[:-1] + DAKU[s[-1]]
            elif c == '゜' and s and s[-1] in HANDAKU:
                s = s[:-1] + HANDAKU[s[-1]]
            else:
                s += c
        if name and any('ァ' <= c <= 'ヶ' for c in s):
            s = s.replace('へ', 'ヘ').replace('べ', 'ベ').replace('ぺ', 'ペ').replace('り', 'リ')  # カタカナに無い絵はひらがなで代用している
        return s

    def list_from(self, addr, count, name=False):
        out, a = [], addr
        for _ in range(count):
            out.append(self.at(a, name))
            a += len(self.raw(a)) + 1
        return out


def entity_name(text, b9, y):
    """人物の番号 y の名前（区画 9 の $8E5B 下位・$8F91 上位。命令 $C2FD）。"""
    return text.at(b9[0xE5B + y] | b9[0xF91 + y] << 8, name=True)


def hero_level(thr, exp):
    """主人公の経験値（24 ビット）からレベルを求める（区画 9 の命令 $9D0D を写した式）。
    上の桁が $1000 に収まるまで右へずらし（ずらした回数 y）、表の値以上の数 x を数えて、レベル = x + 16*y（1 バイトで、256 以上は 0 から数え直す）。"""
    m, y = exp, 0
    while m >> 16 or (m & 0xFFFF) >= 0x1000:
        m >>= 1
        y += 1
    x = sum(1 for t in thr if m >= t)
    return (x + 16 * y) & 255


def extract_growth_and_mercenaries(rom, text, source):
    b9, b14, b15 = rom.bank(9), rom.bank(14), rom.bank(15)
    # --- 主人公のレベル（区画 9。表の下位 $9D52・上位 $9DAC に 90 個。命令 $9D0D。能力の式は区画 14 の命令 $D461）
    thr = [b9[0x1D52 + i] | b9[0x1DAC + i] << 8 for i in range(90)]
    first, hi_bound = [], 10_900_000  # 24 ビットの上限の手前（レベルが 255 を超えて 0 に戻る前）まで、レベルは経験値に対して増え続ける
    for lv in range(1, 256):
        lo, hi = 0, hi_bound
        while lo < hi:
            mid = (lo + hi) // 2
            if hero_level(thr, mid) >= lv:
                hi = mid
            else:
                lo = mid + 1
        first.append(lo)
    hero = {
        'source': source,
        'note': '主人公（レオン）のレベル。経験値は 24 ビット（命令 $D215 で足すだけで、上限は見つからなかった）。'
                'レベルは表（thresholds、90 個）と「上の桁をずらす」規則で決まり、ずらした表の値は大きくなる。'
                'levelFirstExp[i] は、レベル i+1 になる最小の経験値（命令 $9D0D を写した式で数えた。レベル 0 は経験値 0〜7）。'
                '経験値 999,999 でレベル 200、レベル 255 を超えると 0 から数え直す。'
                '能力は命令 $D461 の式：体力 = 800 + 16×レベル、強さ = 47 + (レベル+1)÷2、守り = 47 + レベル÷2、速さ = 55 + レベル（武器・防具の値は別に足す）',
        'levelRule': {'shiftUntilBelow': 4096, 'levelFormula': 'count(thresholds <= shifted) + 16 * shiftCount', 'levelWrap': 256},
        'thresholds': thr,
        'levelFirstExp': first,
        'levelAtExp999999': hero_level(thr, 999999),
        'stats': {'hpBase': b14[0x147B] | b14[0x1481] << 8, 'hpPerLevel': 16, 'strengthBase': 47, 'defenseBase': 47, 'agilityBase': 55},
    }
    json.dump(hero, open(os.path.join(OUT_DIR, 'rom_hero_level.json'), 'w', encoding='utf-8', newline='\n'), ensure_ascii=False, indent=1)

    # --- 傭兵（階級は 1〜10。雇えるのは 1〜5）
    ranks = text.list_from(0x8C6D, 10)
    exp_tbl = [b15[0x76A + k] | b15[0x774 + k] << 8 for k in range(10)]  # 命令 $E758（階級を求める）・$E72E（雇う）
    price = [b14[0x090 + k] | b14[0x095 + k] << 8 for k in range(5)]  # 命令 $C06A（雇う値段。店の文字と一致）
    cap = b14[0x124E] | b14[0x1253] << 8
    stats = [{'hp': b15[0x77D + r] | b15[0x787 + r] << 8, 'strength': b15[0x791 + r], 'defense': b15[0x79B + r], 'agility': b15[0x7A5 + r]}
             for r in range(1, 11)]  # 命令 $B499（戦いの始めの体力）・$B3F7（強さ・守り・速さ）。階級 r の行は表の r 番目
    mercs = []
    for r in range(1, 11):
        mercs.append({
            'rank': r, 'name': ranks[r - 1],
            'hirePrice': price[r - 1] if r <= 5 else None,
            'hireStartExp': exp_tbl[r - 1] if r <= 5 else None,
            'minExp': 0 if r == 1 else exp_tbl[r - 1],
            **stats[r - 1],
        })
    json.dump({
        'source': source,
        'note': '傭兵の階級 1〜10。雇えるのは 1〜5（雇い場の値段と文字「へいし100G…とうし1600G」が一致）。'
                '雇った傭兵の経験値の始めは hireStartExp（階級 1 は 5）。階級は経験値で決まり、minExp 以上で上がる（命令 $E758）。'
                '経験値は戦うたびに敵の経験値の分だけ足され（命令 $D215）、expCap で止まる。'
                '傭兵の名前は個別の初めの階級を持たず、雇った順に names を 1〜30 番目まで順に当てる（31 番目からは 1 番目へ戻る。命令 $E72E の $5E）。'
                'names の 31・32 番目は使われない。stats は戦いのときの体力・強さ・守り・速さ（階級ごとに決まった値）',
        'expCap': cap,
        'ranks': mercs,
        'names': text.list_from(0x85F8, 32),
    }, open(os.path.join(OUT_DIR, 'rom_mercenaries.json'), 'w', encoding='utf-8', newline='\n'), ensure_ascii=False, indent=1)


def main():
    rom = Rom(sys.argv[1])
    text = Text(rom)
    b9, b12, b14 = rom.bank(9), rom.bank(12), rom.bank(14)
    os.makedirs(OUT_DIR, exist_ok=True)
    source = {'rom': 'ミネルバトンサーガ ラゴンの復活 (J).nes（iNES・マッパー 80）', 'sha1': rom.sha1, 'tool': 'Tools/extract_original_rom.py'}

    # 敵と仲間の能力（区画 9。命令 $D4A1〜$D4FF。行 1〜112、人物の番号 = $94B1+行）
    def t9(addr, y):
        return b9[addr - 0x8000 + y]
    units = []
    for y in range(1, 0x71):
        e = t9(0x94B1, y)
        units.append({
            'row': y, 'entity': e, 'name': entity_name(text, b9, e),
            'hp': t9(0x9591, y) | t9(0x9601, y) << 8, 'exp': t9(0x9521, y),
            'strength': t9(0x9671, y), 'defense': t9(0x96E1, y), 'agility': t9(0x9751, y),
            'poisonLevel': t9(0x97C1, y),
            'unknown9827': t9(0x9827, y), 'unknown988D': t9(0x988D, y), 'unknown98F3': t9(0x98F3, y),
            'companion': y >= 103,  # 103〜112 は仲間（毒・経験値の列は使わない）
        })
    json.dump({'source': source, 'note': '体力・経験値・強さ・守り・速さ・毒の重さ。お金は表に無い。unknown で始まる列は意味が分かっていない',
               'units': units}, open(os.path.join(OUT_DIR, 'rom_units.json'), 'w', encoding='utf-8', newline='\n'), ensure_ascii=False, indent=1)

    # 品物（名前は $8688 から数えて 1 番〜。強さ・守り＝区画 12 の $9F96、持てる職業＝$9F64、
    # 値段＝$9F29 の値段の番号 → 区画 14 の $C43D 下位・$C47D 上位）
    item_names = text.list_from(0x8688, 99)
    items = []
    for i in range(1, 87):
        pidx = b12[0x1F29 + i]
        # 60 番（おうかん）からの大事な品は店で売らず、表の外を読むので値段にしない
        price = b14[0x43D + pidx] | b14[0x47D + pidx] << 8 if pidx < 64 and i < 60 else None
        row = {'id': i, 'name': item_names[i - 1], 'power': b12[0x1F96 + i], 'price': price}
        if i <= 49:  # 装備（武器・防具）
            m = b12[0x1F64 + i]
            row['jobsMask'] = m
            row['jobs'] = [j for bit, j in ((4, 'Hero'), (2, 'Commoner'), (1, 'PriestMage')) if m & bit]
        else:
            row['unknown9F64'] = b12[0x1F64 + i]
        items.append(row)
    json.dump({'source': source,
               'note': 'power は武器なら強さ、防具なら守りに足す値（命令 $D515）。弓は 0（原作では弓の強さが使われない）。'
                       'jobs：Hero＝主人公、Commoner＝一般の仲間、PriestMage＝神官と魔導師。50 番からの品の power と unknown9F64 の意味は分かっていない',
               'items': items}, open(os.path.join(OUT_DIR, 'rom_items.json'), 'w', encoding='utf-8', newline='\n'), ensure_ascii=False, indent=1)

    names = {
        'source': source,
        'poison': text.list_from(0x8C9F, 7),  # 毒の重さ 1〜7（命令 $C33F）
        'poisonNote': POISON_NAMES_NOTE,
        'ranks': text.list_from(0x8C6D, 10),  # 傭兵の階級
        'spells': item_names[86:97],
        'entities': [entity_name(text, b9, y) for y in range(185)],
    }
    json.dump(names, open(os.path.join(OUT_DIR, 'rom_names.json'), 'w', encoding='utf-8', newline='\n'), ensure_ascii=False, indent=1)
    extract_growth_and_mercenaries(rom, text, source)
    print('書いた：rom_hero_level.json・rom_mercenaries.json、rom_units.json（%d 行）・rom_items.json（%d 品）・rom_names.json' % (len(units), len(items)))


if __name__ == '__main__':
    main()
