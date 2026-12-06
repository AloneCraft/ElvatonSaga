# ソースの決まりを機械で確かめる（試験の前に Tools/test.bat から呼ぶ）。見つけたら場所を示して終了コード 1。
#
# 決まり 1：配列の要素を、同じ配列の Add・Push・Emplace・Insert などにそのまま渡さない。
#   例 `Items.Add(Items[0]);`。配列が満杯だと、広げるときに元の要素の場所が消え、エンジンの確かめで止まる
#   （2026-12-06 に 2 回：マスターデータの試験と、意味データの参照の試験）。先に別の変数へ写してから足す。
import os
import re
import sys

PATTERN = re.compile(r'\b([A-Za-z_]\w*)\s*\.\s*(Add|AddUnique|Push|Emplace|EmplaceAt|Insert|Append)\s*\(\s*\1\s*\[')
EXTS = ('.cpp', '.h', '.inl')


def find_problems(root):
    problems = []
    for folder, dirs, names in os.walk(root):
        dirs.sort()
        for name in sorted(names):
            if not name.endswith(EXTS):
                continue
            path = os.path.join(folder, name)
            with open(path, encoding='utf-8-sig', errors='replace') as f:
                for number, line in enumerate(f, 1):
                    code = line.split('//', 1)[0]
                    if PATTERN.search(code):
                        problems.append('%s:%d: 配列の要素を同じ配列へそのまま足しています（先に別の変数へ写す）：%s' % (
                            os.path.relpath(path, root).replace('\\', '/'), number, line.strip()))
    return problems


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    root = argv[0] if argv else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Source')
    for stream in (sys.stdout,):
        try:
            stream.reconfigure(errors='replace')
        except (AttributeError, ValueError):
            pass
    problems = find_problems(os.path.abspath(root))
    for p in problems:
        print(p)
    print('ソースの決まりの確かめ：%s' % ('合格' if not problems else '%d 件' % len(problems)))
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
