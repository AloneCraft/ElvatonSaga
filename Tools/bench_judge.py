"""性能の計測 2 回分をまとめて判定する（仕様書 20.01.03・DEC-378：2 回とも合格のときだけ合格）。

使い方：python -I Tools/bench_judge.py [1 回目の json] [2 回目の json]
  省くと Work/CombatProto/bench_perf_run1.json と bench_perf_run2.json を読む。
  ふだんは Tools/bench_twice.bat が、2 回測ってからこれを呼ぶ。

コマの時間そのものの合否は、ゲームが 1 回ごとに記録へ書いた物（judged と verdict）をそのまま使う。ここで目標を決め直さない。
終わりの番号：0 合格／1 不合格／2 判定しない（ファイルが無い・条件が違う・描画なし・目標の決まっていない場面）。
"""
import json
import os
import sys

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT = [os.path.join(PROJECT, 'Work', 'CombatProto', 'bench_perf_run%d.json' % i) for i in (1, 2)]

# 2 回で同じでなければならない条件。(記録の中の場所, 人が読む名前)
# 生き残りの人数（condition の allies・enemies）は回ごとに違いうるので、出した人数で比べる。
SAME = [
    (('condition', 'scene'), '場面'),
    (('spawnedAllies',), '出した味方の数'),
    (('spawnedEnemies',), '出した敵の数'),
    (('screenWidth',), '画面の横'),
    (('screenHeight',), '画面の縦'),
    (('condition', 'visuals'), '人物の表示'),
    (('condition', 'build'), '構成'),
    (('condition', 'engine'), 'エンジンの版'),
    (('condition', 'platform'), '環境'),
    (('condition', 'cpu'), 'CPU'),
    (('condition', 'cores'), 'CPU のコア数'),
    (('condition', 'gpu'), 'GPU'),
    (('condition', 'rendering'), '描画'),
]


def get(record, path):
    for key in path:
        record = record.get(key) if isinstance(record, dict) else None
    return record


def load(path):
    """(記録, 読めなかった理由) を返す。"""
    try:
        with open(path, encoding='utf-8-sig') as f:
            record = json.load(f)
    except OSError:
        return None, '%s が無い（途中で落ちたか、測っていない）' % path
    except ValueError:
        return None, '%s を読めない（壊れている）' % path
    return (record, None) if isinstance(record, dict) else (None, '%s の中身が記録ではない' % path)


def judge(first, second):
    """2 つの記録から (結果, 理由の並び) を返す。結果は pass・fail・not_judged。"""
    reasons = []
    for path, name in SAME:
        a, b = get(first, path), get(second, path)
        if a is None or b is None:
            reasons.append('条件が記録に無い：%s' % name)
        elif a != b:
            reasons.append('条件が違う：%s（%s と %s）' % (name, a, b))
    for number, record in ((1, first), (2, second)):
        if get(record, ('condition', 'rendering')) is not True:
            reasons.append('%d 回目は描画なし' % number)
        if record.get('judged') is not True:
            reasons.append('%d 回目は合否なし（%s）' % (number, record.get('whyNotJudged') or '理由の記録なし'))
    if reasons:
        return 'not_judged', reasons
    verdicts = [first.get('verdict'), second.get('verdict')]
    for number, verdict in enumerate(verdicts, 1):
        if verdict != 'pass':
            reasons.append('%d 回目が合格でない（%s）' % (number, verdict))
    return ('fail', reasons) if reasons else ('pass', [])


def describe(number, record):
    summary = get(record, ('total', 'summary')) or {}
    return '%d 回目：%s・平均 %s ms・遅い 5%% の境 %s ms・%s' % (
        number, get(record, ('condition', 'scene')), summary.get('meanMs', '-'), summary.get('p95Ms', '-'), record.get('verdict', '-'))


NAMES = {'pass': '合格', 'fail': '不合格', 'not_judged': '判定しない'}
CODES = {'pass': 0, 'fail': 1, 'not_judged': 2}


def main(argv):
    if len(argv) not in (0, 2):
        print(__doc__)
        return 2
    records = []
    for path in argv or DEFAULT:
        record, error = load(path)
        if error:
            print('判定しない：' + error)
            return 2
        records.append(record)
        print(describe(len(records), record))
    result, reasons = judge(*records)
    print('2 回の判定：' + NAMES[result])
    for reason in reasons:
        print('  ' + reason)
    return CODES[result]


if __name__ == '__main__':
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    sys.exit(main(sys.argv[1:]))
