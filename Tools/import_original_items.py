# 原作の ROM から取り出した品物の値（ExternalData/original/rom_items.json。Tools/extract_original_rom.py が作る）を、
# GameData/items.json の同じ名前の品へ取り込む。武器（剣・杖・弓）は attackBonus、防具（鎧・兜・盾）は defenseBonus、
# 持てる職業は jobs（全員が持てる品は空の並び）、値段は price。名前が ROM に無い品（仮の品・たま・薬）は変えない。
# 使い方：python -I Tools/import_original_items.py
import json, sys

ITEMS = 'GameData/items.json'
ROM = 'ExternalData/original/rom_items.json'
WEAPON = {'Weapon', 'Staff', 'Bow'}
ARMOR = {'Armor', 'Helmet', 'Shield'}


def jobs_of(rom_jobs):
    if set(rom_jobs) == {'Hero', 'Commoner', 'PriestMage'}:
        return []  # 全員が持てる
    out = []
    for j in rom_jobs:
        out += ['Priest', 'Mage'] if j == 'PriestMage' else [j]
    return out


# まだ GameData に無い原作の装備（店に無い伝説の武具など）を足すときの ID。ROM の品の番号 → ID。
NEW_EQUIP = {5: 'eq_katana', 8: 'eq_leon_tsurugi', 9: 'eq_hikari_tsurugi', 10: 'eq_gura_tsurugi', 14: 'eq_ikazuchi_tsue',
             18: 'eq_gura_yumi', 24: 'eq_silver_mail', 25: 'eq_yuusha_yoroi', 26: 'eq_leon_yoroi', 27: 'eq_hikari_yoroi',
             28: 'eq_gura_yoroi', 38: 'eq_yuusha_kabuto', 39: 'eq_gura_kabuto', 46: 'eq_yuusha_tate', 47: 'eq_leon_tate',
             48: 'eq_hikari_tate', 49: 'eq_gura_tate'}


# 装備でない原作の品で、まだ GameData に無いもの。ROM の品の番号 → (ID, 種類)。
# 56〜58 は店で売る道具（使い捨ての消耗品。効き目はまだ作っていない）。60〜86 は大事な品（貴重品。売れない）。
NEW_OTHER = {56: ('tool_inori_no_wa', 'Consumable'), 57: ('tool_kaze_no_fue', 'Consumable'), 58: ('tool_kagi', 'Consumable'),
             60: ('key_oukan', 'KeyItem'), 61: ('key_fune_no_shinju', 'KeyItem'), 62: ('key_seinaru_fune', 'KeyItem'),
             63: ('key_karon_no_tsue', 'KeyItem'), 64: ('key_mamorifuda', 'KeyItem'), 65: ('key_rora_no_hi', 'KeyItem'),
             66: ('key_ougon_no_kagi', 'KeyItem'), 67: ('key_sabitsuita_kagi', 'KeyItem'), 68: ('key_pendant', 'KeyItem'),
             69: ('key_majo_no_shirushi', 'KeyItem'), 70: ('key_fuuin_no_sho', 'KeyItem'), 71: ('key_ice_doll', 'KeyItem'),
             72: ('key_salamander_no_kawa', 'KeyItem'), 73: ('key_mahou_no_kutsu', 'KeyItem'), 74: ('key_jumon_no_sho', 'KeyItem'),
             75: ('key_midori_no_tama', 'KeyItem'), 76: ('key_aka_no_tama', 'KeyItem'), 77: ('key_ao_no_tama', 'KeyItem'),
             78: ('key_megamizou', 'KeyItem'), 79: ('key_niji_no_tane', 'KeyItem'), 80: ('key_yuusha_no_shirushi', 'KeyItem'),
             81: ('key_hikari_no_shirushi', 'KeyItem'), 82: ('key_ankoku_no_sho', 'KeyItem'), 83: ('key_suishou_dama', 'KeyItem'),
             84: ('key_iitsutae_1', 'KeyItem'), 85: ('key_iitsutae_2', 'KeyItem'), 86: ('key_iitsutae_3', 'KeyItem')}
# ROM の書き方（カタカナの絵が無い文字はひらがなで代用）を、今作の表記に直す
NAME_FIX = {'ぺンダント': 'ペンダント', 'いいつたえのしょ1': 'いいつたえのしょ Ⅰ', 'いいつたえのしょ2': 'いいつたえのしょ Ⅱ',
            'いいつたえのしょ3': 'いいつたえのしょ Ⅲ'}


def add_other(data, rom_by_id):
    have_ids = {it['id'] for it in data['items']}
    added = []
    for rid, (iid, kind) in NEW_OTHER.items():
        if iid in have_ids:
            continue
        r = rom_by_id[rid]
        name = NAME_FIX.get(r['name'], r['name'])
        price = (r['price'] or 0) if kind == 'Consumable' else 0  # 大事な品は売れない（値段 0）
        data['items'].append({'id': iid, 'name': name, 'kind': kind, 'healAmount': 0, 'price': price,
                              'attackBonus': 0, 'defenseBonus': 0, 'maxHpBonus': 0})
        added.append('%s（%s・%s・値段 %d）' % (name, iid, '道具' if kind == 'Consumable' else '大事な品', price))
    return added


def kind_of(rom_id):
    """ROM の品の番号の並び（剣 1〜10・杖 11〜14・弓 15〜18・鎧とマント 19〜31・フードと帽子と兜 32〜39・盾 40〜49）から種類を決める。"""
    if rom_id <= 10:
        return 'Weapon'
    if rom_id <= 14:
        return 'Staff'
    if rom_id <= 18:
        return 'Bow'
    if rom_id <= 31:
        return 'Armor'
    if rom_id <= 39:
        return 'Helmet'
    return 'Shield'


def add_missing(data, rom_by_id):
    have = {it['name'] for it in data['items']}
    added = []
    for rid, iid in NEW_EQUIP.items():
        r = rom_by_id[rid]
        if r['name'] in have:
            continue
        kind = kind_of(rid)
        it = {'id': iid, 'name': r['name'], 'kind': kind, 'healAmount': 0, 'price': r['price'] or 0,
              'attackBonus': r['power'] if kind in WEAPON else 0, 'defenseBonus': r['power'] if kind in ARMOR else 0,
              'maxHpBonus': 0, 'jobs': jobs_of(r['jobs'])}
        if kind == 'Bow':
            it['rangeM'] = 12  # 弓の届く距離は今作の値（DEC-174。原作に距離は無い）
        # 装備の並びの最後（たまの前）へ入れる
        pos = next((i for i, x in enumerate(data['items']) if x['kind'] == 'Ball'), len(data['items']))
        data['items'].insert(pos, it)
        added.append('%s（%s・%s %d・値段 %s）' % (r['name'], iid, '強さ' if kind in WEAPON else '守り', r['power'], it['price']))
    return added


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    data = json.load(open(ITEMS, encoding='utf-8'))
    rom_rows = json.load(open(ROM, encoding='utf-8'))['items']
    rom = {r['name']: r for r in rom_rows}
    by_id = {r['id']: r for r in rom_rows}
    changes = ['足した：' + a for a in add_missing(data, by_id) + add_other(data, by_id)]
    for it in data['items']:
        r = rom.get(it['name'])
        if r is None or it['kind'] not in WEAPON | ARMOR:
            continue
        field = 'attackBonus' if it['kind'] in WEAPON else 'defenseBonus'
        new = {field: r['power'], 'jobs': jobs_of(r['jobs'])}
        if r['price']:
            new['price'] = r['price']
        for k, v in new.items():
            if it.get(k) != v:
                changes.append('%s の %s：%s → %s' % (it['name'], k, it.get(k), v))
                it[k] = v
    open(ITEMS, 'w', encoding='utf-8', newline='\n').write(json.dumps(data, ensure_ascii=False, indent=2) + '\n')
    print('\n'.join(changes) or '変更なし')


if __name__ == '__main__':
    main()
