"""書き出した配布物の「一覧」と「検査」の台本（仕様書 21.02.03 の出荷対象の検査の、機械で確かめられる部分）。

使い方（`python -I Tools/package_inspect.py ...`）：

  inspect <配布物の置き場> [--config Development|Shipping] [--out 一覧.json] [--report 報告.txt]
      一覧を作り、検査する。検査に失敗したら終了コード 1。
      置き場は、ElvatonSaga.exe があるフォルダ（Work/Package/Windows）でも、その親（Work/Package）でもよい。
  diff <一覧A.json> <一覧B.json>
      2 つの一覧を比べる。ファイルまたは識別情報が違えば終了コード 1（違うファイルを示す）。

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
        遊びの試験が残す物（playtest_*）、記録（.log）、ダンプ（.dmp）、ソース（.cpp など）が入っていれば失敗。
        .pdb は、出荷用の構成では失敗、開発用の構成では警告（開発用の書き出しには入る）。
  出荷用の構成だけ：実行ファイル（ルートと Binaries の中）に開発用の起動引数の名前（EvsAutoShot など。ASCII と UTF-16 の両方）が
        残っていれば失敗（ソースで UE_BUILD_SHIPPING により外した物が、本当にバイナリへ入っていないことの確かめ）。
"""
import argparse
import datetime
import fnmatch
import hashlib
import json
import os
import platform
import re
import subprocess
import sys
import zipfile

SCHEMA = 1
PROJECT_NAME = 'ElvatonSaga'
EXE = PROJECT_NAME + '.exe'
ZIP_TOP = PROJECT_NAME
ORIGINAL_DATA_PREFIX = 'elvatonsaga/gamedata/original/'

# 配布物に必ず要る GameData の JSON（プロジェクトの GameData にあるものは、さらに全部要る）。
CORE_GAMEDATA = [
    'battle_talk.json', 'behaviors.json', 'hero_level.json', 'items.json', 'mercenary_ranks.json',
    'people.json', 'quests.json', 'scenario_minimal.json', 'spells.json', 'unit_types.json',
]

DEV_FLAG_RE = re.compile(rb'-Evs(?:AutoShot|Bench|ShotScreens|PlayTest)\w*', re.IGNORECASE)
# 実行ファイルの中の名前は、先頭の - が付かない形（FParse::Param に渡す文字列）で入る。ASCII と UTF-16LE の両方を探す。
DEV_FLAG_WORDS = ('EvsAutoShot', 'EvsBench', 'EvsShotScreens', 'EvsPlayTest')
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
FORBIDDEN_NAME_GLOBS = ['playtest_*', '*.log', '*.dmp', '*.cpp', '*.h', '*.cs', '*.obj', '*.ilk', '*.exp', '*.lib']
# 書き出しの道具が作る Saved 下の物で、混入と見なさない
SAVED_ALLOWED = ['engine/saved/config/windows/manifest.ini']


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


def inspect_files(root, rows, config, platform_dir, project_root):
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

    # --- 原作の ROM から作ったデータ（利用者の決定 2026-12-06：権利の確認が済むまで、警告だけにする）---
    original = [rel for rel in rels if rel.lower().startswith(ORIGINAL_DATA_PREFIX)]
    if original:
        warnings.append('原作の ROM から作ったデータが %d 個入っています（権利の確認が済むまで、配る前に見直す）：%s ほか' % (len(original), original[0]))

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
    errors, warnings = inspect_files(root, rows, args.config, args.platform, project_root)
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
    rows = list_files(root, skip=[out_path])
    errors, _warnings = inspect_files(root, rows, args.config, args.platform, os.path.abspath(args.project_root))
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
    os.replace(temp_path, out_path)
    print('zip を作りました：%s（ファイル %d 個、%.1f MB）' % (out_path, len(rows), os.path.getsize(out_path) / 1048576.0))
    return 0


def main(argv=None):
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(errors='replace')
        except (AttributeError, ValueError):
            pass
    here = os.path.dirname(os.path.abspath(__file__))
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
    p.set_defaults(func=cmd_inspect)
    d = sub.add_parser('diff')
    d.add_argument('a')
    d.add_argument('b')
    d.set_defaults(func=cmd_diff)
    z = sub.add_parser('zip')
    z.add_argument('package')
    z.add_argument('--out', required=True)
    z.add_argument('--config', choices=['Development', 'Shipping'], default='Development')
    z.add_argument('--platform', default='Win64')
    z.add_argument('--project-root', default=os.path.dirname(here))
    z.set_defaults(func=cmd_zip)
    try:
        args = parser.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    return args.func(args)


if __name__ == '__main__':
    sys.exit(main())
