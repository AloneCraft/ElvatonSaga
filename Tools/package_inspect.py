"""書き出した配布物の「一覧」と「検査」の台本（仕様書 21.02.03 の出荷対象の検査の、機械で確かめられる部分）。

使い方（`python -I Tools/package_inspect.py ...`）：

  inspect <配布物の置き場> [--config Development|Shipping] [--out 一覧.json] [--report 報告.txt]
      一覧を作り、検査する。検査に失敗したら終了コード 1。
      置き場は、ElvatonSaga.exe があるフォルダ（Work/Package/Windows）でも、その親（Work/Package）でもよい。
  add-files <配布物の置き場>
      書き出した物へ、同梱の文書（プロジェクトの Distribution/）と、窓の書体・その使用許諾の文（ExternalFonts/）を写す。
      元に無い物は、前に写した古い物を配布物から外す（足りないことは inspect が見つける）。
  diff <一覧A.json> <一覧B.json>
      2 つの一覧を比べる。フォルダごとの大きさの差も出す。ファイルまたは識別情報が違えば終了コード 1（違うファイルを示す）。
  zip <配布物の置き場> --out <zip> [--record 記録.json]
      検査に合格した配布物を 1 つの zip にする。--record を渡すと、zip の SHA-256・大きさ・構成・版・コミットを書く。
      記録は zip の中には入れない。

終了コード：0 = 合格・同じ、1 = 検査の失敗・違いあり、2 = 引数や読み込みの誤り。

一覧（JSON）の持ち方：
  identity  ... 同じ作りなら、書き出しのたびに同じになる値（構成・対象・エンジンの版・ゲームの版・ファイルの一覧）。
  volatile  ... 毎回変わる値（作った時刻・置き場のパス・ファイルの更新時刻・作業ツリーに未保存の変更があるか）。diff は見ない。
  inspection ... 検査の結果（ファイルの一覧から決まるので、同じ作りなら同じ）。

検査の決まり：
  必須：ルートの実行ファイル、<プロジェクト>/Binaries/<対象>/ の実行ファイル（開発用は ElvatonSaga.exe、出荷用は ElvatonSaga-Win64-Shipping.exe）、Content/Paks の pak（.utoc と .ucas は対で）、
        GameData の JSON（基本の一覧と、プロジェクトの GameData にあるもの全部）が読める形で揃っていること。
        プロジェクトの GameData と中身が違うものがあれば失敗（古い書き出しの見逃しを防ぐ）。
  混入：開発用の起動引数（-EvsAutoShot など）を書いた起動の文書、試験・Work・Saved・中間生成物の置き場、
        遊びの試験と計測が残す物（playtest_*・bench_slot*・bench_auto*・bench_EvsSettings.json）、記録（.log）、ダンプ（.dmp）、ソース（.cpp など）が入っていれば失敗。
        .pdb は、出荷用の構成では失敗、開発用の構成では警告（開発用の書き出しには入る）。
  出荷用の構成だけ：実行ファイル（ルートと Binaries の中）に開発用の起動引数の名前（EvsAutoShot など。ASCII と UTF-16 の両方）が
        残っていれば失敗（ソースで UE_BUILD_SHIPPING により外した物が、本当にバイナリへ入っていないことの確かめ）。
  同梱の文書と書体（DEC-348・354）：出荷用の構成では失敗、開発用の構成では警告にする。
        文書 3 つ（遊び方と必要な環境・更新履歴・素材の表記）があり、プロジェクトの Distribution/ と同じ中身であること。
        更新履歴に、DefaultGame.ini の ProjectVersion と同じ版の節があること。
        窓の書体（M PLUS Rounded 1c）と、その使用許諾の全文があること。
  構成によらず失敗：書体を作るときの見本の絵、許していない EvsGame の書体（原作の ROM の字形から作った物。権利の確認が済むまで
        配らない。DEC-065・389）。環境変数 EVS_PACKAGE_EVSGAME_FONT=1 か --allow-evsgame-font で許すと警告になる。
  構成によらず失敗：原作の ROM から取り出した値（rom_*.json。DEC-455）。
  大きさ：展開した後の合計が 10GB を超えたら警告（20.05.02）。
"""
import argparse
import datetime
import fnmatch
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import zipfile

SCHEMA = 1
PROJECT_NAME = 'ElvatonSaga'
EXE = PROJECT_NAME + '.exe'
ZIP_TOP = PROJECT_NAME
# 原作の ROM から取り出した値（DEC-455）。元の置き場所（GameData/original）と、取り出す台本が付ける名前（rom_*.json）の両方で探す。
ORIGINAL_DATA_RE = re.compile(r'(?:^|/)(?:gamedata|externaldata)/original/|(?:^|/)rom_[^/]*\.json$', re.IGNORECASE)

# 配布物に必ず要る GameData の JSON（プロジェクトの GameData にあるものは、さらに全部要る）。
CORE_GAMEDATA = [
    'battle_talk.json', 'behaviors.json', 'hero_level.json', 'items.json', 'mercenary_ranks.json',
    'people.json', 'quests.json', 'scenario_minimal.json', 'spells.json', 'unit_types.json',
]

DEV_FLAG_RE = re.compile(rb'-Evs(?:AutoShot|Bench|ShotScreens|PlayTest)\w*', re.IGNORECASE)
# 実行ファイルの中の名前は、先頭の - が付かない形（FParse::Param に渡す文字列）で入る。ASCII と UTF-16LE の両方を探す。
DEV_FLAG_WORDS = ('EvsAutoShot', 'EvsBench', 'EvsShotScreens', 'EvsShotMaps', 'EvsPlayTest')
DEV_FLAG_BINARY_RES = [
    (re.compile(re.escape(word.encode('ascii')), re.IGNORECASE), word)
    for word in DEV_FLAG_WORDS
] + [
    (re.compile(re.escape(word.encode('utf-16-le')), re.IGNORECASE), word)
    for word in DEV_FLAG_WORDS
]
# 起動引数が書かれうる、小さな文書の拡張子（実行ファイルの中の文字列は対象にしない）
SCAN_EXTS = ('.bat', '.cmd', '.ps1', '.sh', '.txt', '.ini', '.cfg', '.url', '.lnk')
SCAN_NAMES = ('uecommandline.txt',)
SCAN_MAX_BYTES = 1024 * 1024

FORBIDDEN_DIRS = {'work', 'tests', 'test', 'automation', 'testreports', 'intermediate', 'scratch', 'screens', 'source'}
FORBIDDEN_NAME_GLOBS = ['playtest_*', 'bench_slot*', 'bench_auto*', 'bench_EvsSettings.json', '*.log', '*.dmp', '*.cpp', '*.h', '*.cs', '*.obj', '*.ilk', '*.exp', '*.lib']
# 書き出しの道具が作る Saved 下の物で、混入と見なさない
SAVED_ALLOWED = ['engine/saved/config/windows/manifest.ini']


# 配布物に添える文書（21.01.03）。プロジェクトの Distribution/ に置き、配布物では ElvatonSaga.exe と同じ所に並べる。
DOC_SOURCE_DIR = 'Distribution'
DOC_HOWTO = '遊び方と必要な環境.txt'
DOC_HISTORY = '更新履歴.txt'
DOC_CREDITS = '素材の表記.txt'
PACKAGE_DOCS = (DOC_HOWTO, DOC_HISTORY, DOC_CREDITS)
# 更新履歴の版の見出し。例「■ 版 0.1.0（最初の版）」
HISTORY_HEADING_RE = re.compile(r'^■[ \u3000]*版[ \u3000]*([0-9]+(?:\.[0-9]+)*)', re.MULTILINE)

# 窓の書体（DEC-354・389）。ゲームは <プロジェクト>/ExternalFonts/ から読む（EvsUiFont.cpp）。
FONT_DIR = 'ExternalFonts'
FONT_FILE = 'MPLUSRounded1c-Regular.ttf'
FONT_LICENSE = 'MPLUSRounded1c-OFL.txt'
# 使用許諾の全文に必ずある見出し。書体の中の短い表記だけを写した物を、全文と取り違えないために見る
FONT_LICENSE_WORDS = ('SIL OPEN FONT LICENSE', 'PERMISSION & CONDITIONS')
EVSGAME_FONT_GLOB = 'evsgame-*.ttf'
FONT_SAMPLE_GLOB = 'hiragana_sample.*'
EVSGAME_ENV = 'EVS_PACKAGE_EVSGAME_FONT'

# 展開した後の大きさの上限（20.05.02、10GB【仮】）
MAX_UNPACKED_BYTES = 10 * 1024 ** 3


def posix(path):
    return path.replace('\\', '/')


def find_package_root(given):
    """ElvatonSaga.exe があるフォルダを返す。無ければ None。"""
    given = os.path.abspath(given)
    for candidate in (given, os.path.join(given, 'Windows')):
        if os.path.isfile(os.path.join(candidate, EXE)):
            return candidate
    return None


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def list_files(root, skip=()):
    """(相対パス, 大きさ, ハッシュ, 更新時刻) の並び。相対パスは / 区切りで、並びは相対パス順。"""
    skip = {os.path.abspath(s) for s in skip}
    rows = []
    for folder, dirs, names in os.walk(root):
        dirs.sort()
        for name in sorted(names):
            full = os.path.join(folder, name)
            if os.path.abspath(full) in skip:
                continue
            stat = os.stat(full)
            rel = posix(os.path.relpath(full, root))
            mtime = datetime.datetime.fromtimestamp(stat.st_mtime, datetime.timezone.utc).isoformat()
            rows.append((rel, stat.st_size, sha256_of(full), mtime))
    rows.sort(key=lambda r: r[0])
    return rows


def run_git(project_root, *args):
    try:
        out = subprocess.run(['git', '-C', project_root] + list(args), capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.SubprocessError):
        return None
    return out.stdout.strip() if out.returncode == 0 else None


def read_engine_version(engine_root):
    path = os.path.join(engine_root, 'Engine', 'Build', 'Build.version')
    try:
        with open(path, encoding='utf-8-sig') as f:
            v = json.load(f)
        return '%d.%d.%d-%d+%s' % (v['MajorVersion'], v['MinorVersion'], v['PatchVersion'], v['Changelist'], v['BranchName'])
    except (OSError, ValueError, KeyError):
        return None


def read_project_version(project_root):
    try:
        with open(os.path.join(project_root, 'Config', 'DefaultGame.ini'), encoding='utf-8-sig') as f:
            for line in f:
                if line.startswith('ProjectVersion='):
                    return line.split('=', 1)[1].strip()
    except OSError:
        pass
    return None


def is_scanned(rel):
    low = rel.lower()
    base = low.rsplit('/', 1)[-1]
    if base.startswith('manifest_'):
        return False
    return base in SCAN_NAMES or base.endswith(SCAN_EXTS)


def game_exe_name(config):
    """<プロジェクト>/Binaries/<対象>/ に置かれるゲーム本体の実行ファイル名。出荷用は構成名が付く。"""
    return EXE if config != 'Shipping' else '%s-Win64-Shipping.exe' % PROJECT_NAME


def read_package_text(path):
    """同梱の文書を読む。読めなければ None。"""
    try:
        with open(path, encoding='utf-8-sig') as f:
            return f.read()
    except (OSError, ValueError):
        return None


def check_documents(root, by_lower, project_root, problems, warnings):
    """同梱の文書（21.01.03・21.04.03・21.05.03）。足りない物は problems に、知らせるだけの物は warnings に足す。"""
    texts = {}
    for name in PACKAGE_DOCS:
        row = by_lower.get(name.lower())
        if row is None or row[1] == 0:
            problems.append('同梱の文書がありません：%s' % name)
            continue
        texts[name] = read_package_text(os.path.join(root, row[0]))
        if texts[name] is None:
            problems.append('同梱の文書が UTF-8 として読めません：%s' % name)
            continue
        source = os.path.join(project_root, DOC_SOURCE_DIR, name) if project_root else None
        if source and os.path.isfile(source) and sha256_of(source) != row[2]:
            problems.append('同梱の文書がプロジェクトの %s/%s と違います（古い書き出しの疑い）' % (DOC_SOURCE_DIR, name))
    history = texts.get(DOC_HISTORY)
    if history is not None:
        version = read_project_version(project_root) if project_root else None
        if not version:
            problems.append('ゲームの版（ProjectVersion）が読めないので、更新履歴と照らせません')
        elif version not in HISTORY_HEADING_RE.findall(history):
            problems.append('更新履歴に、いまの版の節がありません：版 %s（%s）' % (version, DOC_HISTORY))
    credit = texts.get(DOC_CREDITS)
    # 「未確認」という言葉の説明（かぎかっこ付き）は数えない
    unconfirmed = (credit or '').replace('「未確認」', '').count('未確認')
    if unconfirmed:
        warnings.append('素材の表記に未確認の欄が %d か所残っています（配る前に利用者が確かめる）：%s' % (unconfirmed, DOC_CREDITS))


def check_fonts(root, rows, by_lower, allow_evsgame, problems, errors, warnings):
    """窓の書体と使用許諾の文（DEC-354(2)）。足りない物は problems に、入っていてはいけない物は errors に足す。"""
    font_dir = '%s/%s/' % (PROJECT_NAME, FONT_DIR)
    font = by_lower.get((font_dir + FONT_FILE).lower())
    if font is None or font[1] == 0:
        problems.append('窓の書体がありません（標準の書体で出てしまう）：%s%s' % (font_dir, FONT_FILE))
    text = None
    licence = by_lower.get((font_dir + FONT_LICENSE).lower())
    if licence is not None:
        text = read_package_text(os.path.join(root, licence[0]))
    if not text or not text.strip():
        problems.append('書体の使用許諾の文がありません：%s%s' % (font_dir, FONT_LICENSE))
    elif any(word not in text.upper() for word in FONT_LICENSE_WORDS):
        problems.append('書体の使用許諾の文が、全文に見えません：%s%s' % (font_dir, FONT_LICENSE))
    for row in rows:
        base = row[0].lower().rsplit('/', 1)[-1]
        if fnmatch.fnmatch(base, FONT_SAMPLE_GLOB):
            errors.append('書体を作るときの見本の絵が混ざっています：%s' % row[0])
        elif fnmatch.fnmatch(base, EVSGAME_FONT_GLOB):
            if allow_evsgame:
                warnings.append('原作の字形から作った書体が入っています（配る前に権利の確認が要る）：%s' % row[0])
            else:
                errors.append('原作の字形から作った書体が、許していないのに入っています：%s' % row[0])


def inspect_files(root, rows, config, platform_dir, project_root, allow_evsgame=False, max_bytes=MAX_UNPACKED_BYTES):
    """検査して (errors, warnings) を返す。どれも「どのファイルか」を含む文字列。"""
    errors, warnings = [], []
    rels = [r[0] for r in rows]
    by_rel = {r[0]: r for r in rows}
    lower = {r.lower(): r for r in rels}

    # --- 必須 ---
    for need in (EXE, '%s/Binaries/%s/%s' % (PROJECT_NAME, platform_dir, game_exe_name(config))):
        if need.lower() not in lower:
            errors.append('必須のファイルがありません：%s' % need)
    paks_dir = '%s/Content/Paks/' % PROJECT_NAME
    pak_names = [r for r in rels if r.lower().startswith(paks_dir.lower())]
    paks = [r for r in pak_names if r.lower().endswith('.pak')]
    if not paks:
        errors.append('pak がありません：%s*.pak' % paks_dir)
    for ext_a, ext_b in (('.utoc', '.ucas'), ('.ucas', '.utoc')):
        for r in pak_names:
            if r.lower().endswith(ext_a) and (r[:-len(ext_a)] + ext_b).lower() not in lower:
                errors.append('対のファイルがありません：%s の %s' % (r, ext_b))
    for r in rels:
        if r.lower().endswith('.pak') and by_rel[r][1] == 0:
            errors.append('大きさが 0 の pak：%s' % r)

    gd_dir = '%s/GameData/' % PROJECT_NAME
    need_gd = set(CORE_GAMEDATA)
    source_gd = os.path.join(project_root, 'GameData') if project_root else None
    source_hash = {}
    if source_gd and os.path.isdir(source_gd):
        for folder, _dirs, names in os.walk(source_gd):
            for name in names:
                if name.lower().endswith('.json'):
                    full = os.path.join(folder, name)
                    source_hash[posix(os.path.relpath(full, source_gd))] = sha256_of(full)
        need_gd |= set(source_hash)
    for name in sorted(need_gd):
        rel = gd_dir + name
        row = lower.get(rel.lower())
        if row is None:
            errors.append('必須の GameData がありません：%s' % rel)
            continue
        try:
            with open(os.path.join(root, row), encoding='utf-8-sig') as f:
                json.load(f)
        except (OSError, ValueError) as error:
            errors.append('GameData が JSON として読めません：%s（%s）' % (row, error))
            continue
        if name in source_hash and by_rel[row][2] != source_hash[name]:
            errors.append('GameData がプロジェクトの GameData/%s と違います（古い書き出しの疑い）：%s' % (name, row))

    # --- 同梱の文書と、窓の書体（足りない物は、出荷用では失敗、開発用では警告）---
    by_lower = {r[0].lower(): r for r in rows}
    problems = errors if config == 'Shipping' else warnings
    check_documents(root, by_lower, project_root, problems, warnings)
    check_fonts(root, rows, by_lower, allow_evsgame, problems, errors, warnings)

    # --- 展開した後の大きさ ---
    total = sum(r[1] for r in rows)
    if total > max_bytes:
        warnings.append('展開した後の大きさが上限を超えています：%s バイト（上限 %s バイト）' % (format(total, ','), format(max_bytes, ',')))

    # --- 原作の ROM から作ったデータ（利用者の決定 2026-12-25：配布物に入れない。DEC-455）---
    original = [rel for rel in rels if ORIGINAL_DATA_RE.search(rel)]
    if original:
        errors.append('原作の ROM から作ったデータが %d 個入っています（配布物には入れない。ExternalData/original に置く）：%s ほか' % (len(original), original[0]))

    # --- 出荷用の構成：実行ファイルに開発用の起動引数の名前が残っていないこと ---
    if config == 'Shipping':
        exe_prefix = '%s/binaries/' % PROJECT_NAME.lower()
        for rel in rels:
            low = rel.lower()
            if not low.endswith('.exe') or (low != EXE.lower() and not low.startswith(exe_prefix)):
                continue
            try:
                with open(os.path.join(root, rel), 'rb') as f:
                    data = f.read()
            except OSError:
                continue
            word = next((w for pattern, w in DEV_FLAG_BINARY_RES if pattern.search(data)), None)
            if word:
                errors.append('出荷用の実行ファイルに開発用の起動引数の名前が残っています（%s）：%s' % (word, rel))

    # --- 混入 ---
    for rel in rels:
        low = rel.lower()
        parts = low.split('/')
        base = parts[-1]
        dirs = parts[:-1]
        bad_dir = next((d for d in dirs if d in FORBIDDEN_DIRS), None)
        if bad_dir:
            errors.append('開発用の置き場の物が混ざっています（%s/）：%s' % (bad_dir, rel))
            continue
        if 'saved' in dirs and low not in SAVED_ALLOWED:
            errors.append('Saved の物が混ざっています：%s' % rel)
            continue
        if any(fnmatch.fnmatch(base, g) for g in FORBIDDEN_NAME_GLOBS):
            errors.append('開発用・試験の物が混ざっています：%s' % rel)
            continue
        if base.endswith('.pdb'):
            (errors if config == 'Shipping' else warnings).append(
                '.pdb（デバッグ用の記録）が入っています：%s%s' % (rel, '' if config == 'Shipping' else '（開発用の構成では入る。出荷用では失敗）'))
            continue
        if is_scanned(rel) and by_rel[rel][1] <= SCAN_MAX_BYTES:
            try:
                with open(os.path.join(root, rel), 'rb') as f:
                    data = f.read()
            except OSError:
                continue
            hit = DEV_FLAG_RE.search(data) or DEV_FLAG_RE.search(data.replace(b'\x00', b''))
            if hit:
                errors.append('開発用の起動引数 %s が書かれています：%s' % (hit.group(0).decode('ascii', 'replace'), rel))
    return errors, warnings


def build_manifest(root, rows, args, project_root, errors, warnings):
    engine_root = args.engine_root
    commit = run_git(project_root, 'rev-parse', 'HEAD') if project_root else None
    dirty = None
    if commit:
        status = run_git(project_root, 'status', '--porcelain')
        dirty = bool(status) if status is not None else None
    engine_version = read_engine_version(engine_root)
    if engine_version is None:
        warnings.append('エンジンの版を読めませんでした（%s）' % engine_root)
    if commit is None:
        warnings.append('ゲームの版（git のコミット）を取れませんでした')
    return {
        'schema': SCHEMA,
        'identity': {
            'config': args.config,
            'platform': args.platform,
            'engine_version': engine_version,
            'game_version': {'commit': commit, 'project_version': read_project_version(project_root) if project_root else None},
            'file_count': len(rows),
            'total_bytes': sum(r[1] for r in rows),
            'files': [{'path': r[0], 'size': r[1], 'sha256': r[2]} for r in rows],
        },
        'inspection': {'ok': not errors, 'errors': sorted(errors), 'warnings': sorted(warnings)},
        'volatile': {
            'created_at': datetime.datetime.now(datetime.timezone.utc).isoformat(),
            'package_root': root,
            'host': platform.node(),
            'git_dirty': dirty,
            'file_mtimes': {r[0]: r[3] for r in rows},
        },
    }


def cmd_inspect(args):
    root = find_package_root(args.package)
    if root is None:
        print('配布物の置き場に %s がありません：%s' % (EXE, args.package))
        return 1
    project_root = os.path.abspath(args.project_root)
    out_path = os.path.abspath(args.out) if args.out else None
    rows = list_files(root, skip=[out_path] if out_path else [])
    errors, warnings = inspect_files(root, rows, args.config, args.platform, project_root, args.allow_evsgame_font, args.max_bytes)
    manifest = build_manifest(root, rows, args, project_root, errors, warnings)
    if out_path:
        os.makedirs(os.path.dirname(out_path), exist_ok=True)
        with open(out_path, 'w', encoding='utf-8', newline='\n') as f:
            json.dump(manifest, f, ensure_ascii=False, indent=1, sort_keys=True)
            f.write('\n')
    lines = ['配布物の検査：%s（構成 %s、対象 %s、ファイル %d 個、%.1f MB）' % (
        root, args.config, args.platform, len(rows), manifest['identity']['total_bytes'] / 1048576.0)]
    lines += ['  警告：%s' % w for w in warnings]
    lines += ['  失敗：%s' % e for e in errors]
    lines.append('検査の結果：%s' % ('合格' if not errors else '失敗（%d 件）' % len(errors)))
    if out_path:
        lines.append('一覧：%s' % out_path)
    text = '\n'.join(lines)
    print(text)
    if args.report:
        os.makedirs(os.path.dirname(os.path.abspath(args.report)), exist_ok=True)
        with open(args.report, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text + '\n')
    return 1 if errors else 0


def cmd_add_files(args):
    """書き出した物へ、同梱の文書・窓の書体・使用許諾の文を写す。検査と zip の前に 1 回呼ぶ（Tools/package.bat）。"""
    root = find_package_root(args.package)
    if root is None:
        print('配布物の置き場に %s がありません：%s' % (EXE, args.package))
        return 1
    project_root = os.path.abspath(args.project_root)
    font_source = os.path.join(project_root, FONT_DIR)
    font_target = os.path.join(root, PROJECT_NAME, FONT_DIR)
    pairs = [(os.path.join(project_root, DOC_SOURCE_DIR, name), os.path.join(root, name)) for name in PACKAGE_DOCS]
    pairs += [(os.path.join(font_source, name), os.path.join(font_target, name)) for name in (FONT_FILE, FONT_LICENSE)]
    # EvsGame は、許したときだけ写す。許していないときは、前の書き出しで入れた物も外す。
    names = set()
    for folder in (font_source, font_target):
        if os.path.isdir(folder):
            names |= {n for n in os.listdir(folder) if fnmatch.fnmatch(n.lower(), EVSGAME_FONT_GLOB)}
    for name in sorted(names):
        pairs.append((os.path.join(font_source, name) if args.allow_evsgame_font else None, os.path.join(font_target, name)))
    try:
        for source, target in pairs:
            rel = posix(os.path.relpath(target, root))
            if source and os.path.isfile(source):
                os.makedirs(os.path.dirname(target), exist_ok=True)
                shutil.copyfile(source, target)
                print('写しました：%s' % rel)
                continue
            if os.path.isfile(target):
                os.remove(target)
                print('前の書き出しの物を外しました：%s' % rel)
            if source:
                print('元のファイルがありません：%s' % source)
    except OSError as error:
        print('配布物へ写せませんでした：%s' % error)
        return 1
    return 0


def folder_of(path, depth=3):
    """大きさをまとめるフォルダ。上から depth 段まで（例 ElvatonSaga/Content/Paks）。"""
    parts = path.split('/')[:-1][:depth]
    return '/'.join(parts) if parts else '（いちばん上）'


def folder_size_lines(a_files, b_files):
    """フォルダごとの大きさ（前・後・差）の表（20.05.03）。"""
    sizes = {}
    for side, files in ((0, a_files), (1, b_files)):
        for f in files:
            sizes.setdefault(folder_of(f['path']), [0, 0])[side] += f['size']
    lines = ['フォルダごとの大きさ（バイト）：前 / 後 / 差']
    for folder in sorted(sizes):
        before, after = sizes[folder]
        lines.append('  %s：%s / %s / %s' % (folder, format(before, ','), format(after, ','), format(after - before, '+,')))
    before, after = (sum(s[side] for s in sizes.values()) for side in (0, 1))
    lines.append('  合計：%s / %s / %s' % (format(before, ','), format(after, ','), format(after - before, '+,')))
    return lines


def cmd_diff(args):
    try:
        loaded = []
        for p in (args.a, args.b):
            with open(p, encoding='utf-8-sig') as f:
                loaded.append(json.load(f)['identity'])
    except (OSError, ValueError, KeyError) as error:
        print('一覧を読めません：%s' % error)
        return 2
    a, b = loaded
    diffs = []
    for key in ('config', 'platform', 'engine_version', 'game_version'):
        if a.get(key) != b.get(key):
            diffs.append('識別情報 %s が違います：%s -> %s' % (key, a.get(key), b.get(key)))
    fa = {f['path']: f for f in a.get('files', [])}
    fb = {f['path']: f for f in b.get('files', [])}
    for path in sorted(set(fa) - set(fb)):
        diffs.append('Bにありません：%s' % path)
    for path in sorted(set(fb) - set(fa)):
        diffs.append('Aにありません：%s' % path)
    for path in sorted(set(fa) & set(fb)):
        if fa[path]['sha256'] != fb[path]['sha256'] or fa[path]['size'] != fb[path]['size']:
            diffs.append('中身が違います：%s（%d -> %d バイト）' % (path, fa[path]['size'], fb[path]['size']))
    for d in diffs:
        print(d)
    print('\n'.join(folder_size_lines(a.get('files', []), b.get('files', []))))
    print('比べた結果：%s' % ('同じ' if not diffs else '違いが %d 件' % len(diffs)))
    return 1 if diffs else 0


def cmd_zip(args):
    """検査に合格した配布物だけを 1 つの zip にまとめる（利用者の決定 2026-12-06「zip にまとめて配る」）。
    zip の中は「ElvatonSaga/」の下に並ぶ。展開して ElvatonSaga/ElvatonSaga.exe を起動する。
    同じ中身なら同じ zip になるよう、並びは相対パス順、時刻は固定（1980-01-01）。"""
    root = find_package_root(args.package)
    if root is None:
        print('配布物の置き場に %s がありません：%s' % (EXE, args.package))
        return 1
    out_path = os.path.abspath(args.out)
    record_path = os.path.abspath(args.record) if args.record else None
    project_root = os.path.abspath(args.project_root)
    rows = list_files(root, skip=[out_path, record_path] if record_path else [out_path])
    errors, _warnings = inspect_files(root, rows, args.config, args.platform, project_root, args.allow_evsgame_font)
    if errors:
        for e in errors:
            print('  失敗：%s' % e)
        print('検査に通らないので、zip は作りません')
        return 1
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    temp_path = out_path + '.part'
    with zipfile.ZipFile(temp_path, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for rel, _size, _digest, _mtime in rows:
            info = zipfile.ZipInfo(ZIP_TOP + '/' + rel, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            with open(os.path.join(root, rel), 'rb') as src, z.open(info, 'w') as dst:
                for chunk in iter(lambda: src.read(1024 * 1024), b''):
                    dst.write(chunk)
    # 前の zip の記録が、新しい zip の隣に残らないようにする（この後で止まっても、食い違う組にならない）
    if record_path and os.path.isfile(record_path):
        os.remove(record_path)
    os.replace(temp_path, out_path)
    digest = sha256_of(out_path)
    print('zip を作りました：%s（ファイル %d 個、%.1f MB）' % (out_path, len(rows), os.path.getsize(out_path) / 1048576.0))
    print('zip の SHA-256：%s' % digest)
    if record_path:
        write_zip_record(record_path, out_path, digest, rows, args, project_root)
        print('zip の記録：%s' % record_path)
    return 0


def write_zip_record(record_path, zip_path, digest, rows, args, project_root):
    """どの zip かを後で見分けるための記録（21.02.03）。zip の外に置く。"""
    commit = run_git(project_root, 'rev-parse', 'HEAD')
    status = run_git(project_root, 'status', '--porcelain') if commit else None
    record = {
        'schema': SCHEMA,
        'zip': os.path.basename(zip_path),
        'sha256': digest,
        'zip_bytes': os.path.getsize(zip_path),
        'config': args.config,
        'platform': args.platform,
        'project_version': read_project_version(project_root),
        'commit': commit,
        'git_dirty': bool(status) if status is not None else None,
        'file_count': len(rows),
        'unpacked_bytes': sum(r[1] for r in rows),
        'created_at': datetime.datetime.now(datetime.timezone.utc).isoformat(),
    }
    if commit is None:
        print('  警告：ゲームの版（git のコミット）を取れませんでした')
    os.makedirs(os.path.dirname(record_path), exist_ok=True)
    with open(record_path, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(record, f, ensure_ascii=False, indent=1, sort_keys=True)
        f.write('\n')


def main(argv=None):
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(errors='replace')
        except (AttributeError, ValueError):
            pass
    here = os.path.dirname(os.path.abspath(__file__))

    def add_font_option(command):
        command.add_argument('--allow-evsgame-font', action='store_true', default=os.environ.get(EVSGAME_ENV) == '1')

    parser = argparse.ArgumentParser(description='配布物の一覧と検査')
    sub = parser.add_subparsers(dest='command', required=True)
    p = sub.add_parser('inspect')
    p.add_argument('package')
    p.add_argument('--config', choices=['Development', 'Shipping'], default='Development')
    p.add_argument('--platform', default='Win64')
    p.add_argument('--out')
    p.add_argument('--report')
    p.add_argument('--project-root', default=os.path.dirname(here))
    p.add_argument('--engine-root', default=os.environ.get('EVS_ENGINE_ROOT', 'G:/Program Files/Epic Games/UE_5.8'))
    p.add_argument('--max-bytes', type=int, default=MAX_UNPACKED_BYTES)
    add_font_option(p)
    p.set_defaults(func=cmd_inspect)
    s = sub.add_parser('add-files')
    s.add_argument('package')
    s.add_argument('--project-root', default=os.path.dirname(here))
    add_font_option(s)
    s.set_defaults(func=cmd_add_files)
    d = sub.add_parser('diff')
    d.add_argument('a')
    d.add_argument('b')
    d.set_defaults(func=cmd_diff)
    z = sub.add_parser('zip')
    z.add_argument('package')
    z.add_argument('--out', required=True)
    z.add_argument('--record')
    z.add_argument('--config', choices=['Development', 'Shipping'], default='Development')
    z.add_argument('--platform', default='Win64')
    z.add_argument('--project-root', default=os.path.dirname(here))
    add_font_option(z)
    z.set_defaults(func=cmd_zip)
    try:
        args = parser.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    return args.func(args)


if __name__ == '__main__':
    sys.exit(main())
