# 原作（ファミコン版『ミネルバトンサーガ ラゴンの復活』）の ROM から、事実のデータ（名前と数値）だけを取り出し、
# GameData/original/ の JSON に書く。ROM は読むだけで、動かさない・書き換えない。ROM そのものはプロジェクトに入れない。
# 使い方：python -I Tools/extract_original_rom.py <ROM のパス>
# 対象の ROM：改造されていない元の形（iNES の見出し、マッパー 80）。指紋（SHA1）が違えば止まる。
# 表の場所と意味は、命令を読み解いて確かめた（仕様書/実装仕様/原作の資料.md の「原作の ROM」）。
import hashlib, json, os, sys

EXPECTED_SHA1 = '10fb4589aab0f9f5ea04ba0ffe089ed2e2c2855c'
OUT_DIR = os.path.join(os.path.dirname(__file__), '..', 'GameData', 'original')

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
    print('書いた：rom_units.json（%d 行）・rom_items.json（%d 品）・rom_names.json' % (len(units), len(items)))


if __name__ == '__main__':
    main()
