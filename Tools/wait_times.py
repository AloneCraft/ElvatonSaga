"""起動・はじめから・記録の読み込みの待ち時間を測る（仕様書 20.06）。

使い方：
  python -I Tools/wait_times.py          3 回起動して、中央値で判定する（Work/CombatProto/wait_latest.json）
  python -I Tools/wait_times.py first    1 回だけ起動して、判定せずに残す（wait_first.json）。PC を起動し直した直後の、初回の値に使う
  --exe "書き出した本体の exe"           エディターの exe の代わりに、書き出した物（Development）を測る

ゲームは -EvsBenchWait で起動し、窓も音も出さず、操作もしない。exe を起動する直前の時刻を -EvsBenchWaitFrom で渡し、
題名を選べるようになるまでの時間をゲームの側で数える。書き出した物では、結果は本体のそばの Work/CombatProto に出る。
終わりの番号：0 合格（first では測れた）／1 不合格／2 判定しない（測れなかった）。
"""
import argparse
import json
import os
import subprocess
import sys
import time

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EDITOR = r'G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
RUNS = 3
RUN_TIMEOUT_SEC = 1200  # 止まったままにしないための打ち切り。合否の目標ではない
LABELS = (('bootSeconds', '起動'), ('newGameSeconds', 'はじめから'), ('loadSeconds', '読み込み'))


def output_dir(exe):
    """結果の置き場。書き出した物では、本体（Binaries/Win64 の exe）から見たゲームのフォルダーの下。"""
    if not exe:
        return os.path.join(PROJECT, 'Work', 'CombatProto')
    folder = os.path.dirname(os.path.abspath(exe))
    if os.path.basename(folder).lower() == 'win64' and os.path.basename(os.path.dirname(folder)).lower() == 'binaries':
        game = os.path.dirname(os.path.dirname(folder))
    else:
        game = os.path.join(folder, 'ElvatonSaga')  # 書き出した物のいちばん上にある、小さな起動用の exe
    return os.path.join(game, 'Work', 'CombatProto')


def command(exe, number, now):
    """起動の引数。number が 0 なら番号なし（初回だけの回）。"""
    args = [exe] if exe else [EDITOR, os.path.join(PROJECT, 'ElvatonSaga.uproject'), '-game']
    # -ForceRes が無いと、エンジンが 888×500 まで縮める。大きさが違えば、ゲームは測らずに終わる。
    args += ['-RenderOffscreen', '-ResX=1920', '-ResY=1080', '-ForceRes', '-unattended', '-nosplash', '-nosound', '-EvsBenchWait',
             '-EvsBenchWaitFrom=%.3f' % now]
    if number:
        args.append('-EvsBenchRun=%d' % number)
    args.append('-abslog=%s' % os.path.join(PROJECT, 'Work', 'Logs', 'wait_%s.log' % (number or 'first')))
    return args


def remove(path):
    if os.path.exists(path):
        os.remove(path)


def read(path):
    try:
        with open(path, encoding='utf-8-sig') as f:
            data = json.load(f)
    except (OSError, ValueError):
        return None
    return data if isinstance(data, dict) else None


def launch(exe, number):
    """1 回起動して終わるまで待つ。時間切れなら、自分が起動したゲームだけを止める。"""
    process = subprocess.Popen(command(exe, number, time.time()))
    try:
        return process.wait(timeout=RUN_TIMEOUT_SEC)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
        return None


def show_run(name, run):
    if run is None:
        print('%s：結果のファイルが無い' % name)
        return
    print('%s：%s%s' % (name, '・'.join('%s %.1f 秒' % (label, run.get(key, -1)) for key, label in LABELS),
                       '・' + run['error'] if run.get('error') else ''))


def summarize(summary):
    """まとめの記録を表示して、終わりの番号を返す。"""
    if summary is None:
        print('判定しない：まとめのファイルが無い')
        return 2
    names = {'pass': '合格', 'fail': '不合格', 'not_judged': '判定しない'}
    for key, label in LABELS:
        item = summary.get(key) or {}
        print('%s：中央値 %.1f 秒（%s 回・目標 %s 秒以内）%s' % (label, item.get('medianSeconds', 0), item.get('runs', 0), item.get('maxSeconds', '-'),
                                                  names.get(item.get('verdict'), '判定しない')))
    verdict = summary.get('verdict')
    print('まとめ：' + names.get(verdict, '判定しない'))
    return {'pass': 0, 'fail': 1}.get(verdict, 2)


def main(argv, launcher=launch):
    parser = argparse.ArgumentParser(description='待ち時間を測る')
    parser.add_argument('mode', nargs='?', choices=['three', 'first'], default='three')
    parser.add_argument('--exe', default='')
    args = parser.parse_args(argv)
    out = output_dir(args.exe)
    os.makedirs(os.path.join(PROJECT, 'Work', 'Logs'), exist_ok=True)
    if args.mode == 'first':
        single, kept = os.path.join(out, 'wait_single.json'), os.path.join(out, 'wait_first.json')
        remove(single)
        launcher(args.exe, 0)
        run = read(single)
        show_run('初回', run)
        if run is None or run.get('error'):
            return 2
        os.replace(single, kept)
        return 0
    # 前の結果が残っていると、途中で落ちた回に前の値が混ざるので、先に全部消す。
    paths = [os.path.join(out, 'wait_run%d.json' % i) for i in range(1, RUNS + 1)]
    latest = os.path.join(out, 'wait_latest.json')
    for path in paths + [latest]:
        remove(path)
    for number, path in enumerate(paths, 1):
        launcher(args.exe, number)
        show_run('%d 回目' % number, read(path))
    if any(read(path) is None for path in paths):
        print('判定しない：測れなかった回がある')
        return 2
    return summarize(read(latest))


if __name__ == '__main__':
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    sys.exit(main(sys.argv[1:]))
