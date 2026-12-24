# ソースの決まりを機械で確かめる（試験の前に Tools/test.bat から呼ぶ）。見つけたら場所を示して終了コード 1。
#
# 決まり 1：配列の要素を、同じ配列の Add・Push・Emplace・Insert などにそのまま渡さない。
#   例 `Items.Add(Items[0]);`。配列が満杯だと、広げるときに元の要素の場所が消え、エンジンの確かめで止まる
#   （2026-12-06 に 2 回：マスターデータの試験と、意味データの参照の試験）。先に別の変数へ写してから足す。
# 決まり 2：自動試験の名前が、別の試験の名前の頭（「名前.」で始まる）になってはいけない。
#   例 `Evs.Game.Rules.WorldTime` と `Evs.Game.Rules.WorldTime.Boundary` が両方あると、前の方は試験ではなく
#   まとまりの見出しとして扱われ、黙って流れなくなる（2026-12-06 に 2 回）。新しい方の名前を分ける。
#   試験の名前も、ソースの中で重なってはいけない。
# 決まり 3：自動試験（IMPLEMENT_…AUTOMATION_TEST）は `#if WITH_DEV_AUTOMATION_TESTS` などの試験の範囲の中に書く。
#   範囲の外にあると、開発用のビルドでは通るが、出荷用の構成（Shipping）のビルドで止まる
#   （2026-12-07：EvsGameTests.cpp の途中に #endif があり、後から足した試験が範囲の外に出ていた）。
# 決まり 4：モジュールの依存は上から下への一方向（実装仕様「全体骨格」の表。DEC-348）。
#   ほかのモジュールの Public/ にあるヘッダーを読み込むとき、その向きが ALLOWED に無ければ誤り。
import os
import re
import sys

# 配列の式は「名前」だけでなく「名前[添字].名前->名前」のような、何かの中の配列も含む
# （2026-12-07：F.Towns[0].ItemShop.Add(F.Towns[0].ItemShop[0]) を見逃して、試験が止まった）。
_PATH = r'(?<![\w.>\]])((?:[A-Za-z_]\w*(?:\s*\[[^\[\]]*\])*)(?:\s*(?:\.|->)\s*[A-Za-z_]\w*(?:\s*\[[^\[\]]*\])*)*)'
PATTERN = re.compile(_PATH + r'\s*(?:\.|->)\s*(Add|AddUnique|Push|Emplace|EmplaceAt|Insert|Append)\s*\(\s*\1\s*\[')
TEST_NAME = re.compile(r'IMPLEMENT_[A-Z_]*AUTOMATION_TEST\s*\(\s*\w+\s*,\s*"([^"]+)"')
TEST_GUARD = re.compile(r'WITH_DEV_AUTOMATION_TESTS|WITH_AUTOMATION_TESTS|WITH_EDITOR')
EXTS = ('.cpp', '.h', '.inl')
INCLUDE = re.compile(r'^\s*#\s*include\s*"([^"]+)"')
ALLOWED = {
    'EvsWorldCore': set(),
    'EvsWorldRuntime': {'EvsWorldCore'},
    'EvsMass': {'EvsWorldCore', 'EvsWorldRuntime'},
    'ElvatonSaga': {'EvsWorldCore', 'EvsWorldRuntime', 'EvsMass'},
    'EvsWorldEditor': {'EvsWorldCore', 'EvsWorldRuntime', 'EvsMass', 'ElvatonSaga'},
}


def walk_sources(root):
    for folder, dirs, names in os.walk(root):
        dirs.sort()
        for name in sorted(names):
            if name.endswith(EXTS):
                yield os.path.join(folder, name)


def collect_public_headers(root):
    """ヘッダーのファイル名 → それを Public/ に持つモジュールの集合。"""
    owners = {}
    for module in ALLOWED:
        for path in walk_sources(os.path.join(root, module, 'Public')):
            if path.endswith('.h'):
                owners.setdefault(os.path.basename(path), set()).add(module)
    return owners


def find_wrong_owner(module, header, owners):
    """依存してはいけない相手のヘッダーなら、その相手の名前。よければ None（同じ名前が 2 か所にあって疑わしいときは通す）。"""
    found = owners.get(header, set())
    if module not in ALLOWED or not found or module in found or found & ALLOWED[module]:
        return None
    return sorted(found)[0]


def find_problems(root):
    problems = []
    owners = collect_public_headers(root)
    tests = {}
    for path in walk_sources(root):
        rel = os.path.relpath(path, root).replace('\\', '/')
        stack = []  # いま中にいる #if の並び（試験の範囲なら True）
        with open(path, encoding='utf-8-sig', errors='replace') as f:
            for number, line in enumerate(f, 1):
                code = line.split('//', 1)[0]
                directive = code.strip()
                if directive.startswith('#if'):
                    stack.append(TEST_GUARD.search(directive) is not None)
                elif directive.startswith('#endif') and stack:
                    stack.pop()
                if TEST_NAME.search(code) and not any(stack):
                    problems.append('%s:%d: 試験が試験の範囲（#if WITH_DEV_AUTOMATION_TESTS など）の外にあります（出荷用の構成で止まる）' % (rel, number))
                include = INCLUDE.match(code)
                if include:
                    module = rel.split('/', 1)[0]
                    header = os.path.basename(include.group(1))
                    other = find_wrong_owner(module, header, owners)
                    if other:
                        problems.append('%s:%d: モジュール %s が、依存してよくない %s のヘッダー %s を読み込んでいます（全体骨格の依存の向き）' % (rel, number, module, other, header))
                if PATTERN.search(code):
                    problems.append('%s:%d: 配列の要素を同じ配列へそのまま足しています（先に別の変数へ写す）：%s' % (rel, number, line.strip()))
                m = TEST_NAME.search(code)
                if m:
                    tests.setdefault(m.group(1), []).append('%s:%d' % (rel, number))
    for name, places in sorted(tests.items()):
        if len(places) > 1:
            problems.append('試験の名前 %s が重なっています：%s' % (name, '、'.join(places)))
    names = sorted(tests)
    for name in names:
        for other in names:
            if other.startswith(name + '.'):
                problems.append('%s: 試験 %s が、試験 %s の名前の頭になっています（前の方が見出し扱いになり流れない。新しい方の名前を分ける）' % (
                    tests[name][0], name, other))
    return problems, len(tests)


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    root = argv[0] if argv else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Source')
    for stream in (sys.stdout,):
        try:
            stream.reconfigure(errors='replace')
        except (AttributeError, ValueError):
            pass
    problems, test_count = find_problems(os.path.abspath(root))
    for p in problems:
        print(p)
    print('ソースの決まりの確かめ：%s（試験の名前 %d 件）' % ('合格' if not problems else '%d 件' % len(problems), test_count))
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
