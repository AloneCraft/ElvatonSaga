"""GPU の時間（コマごと）の記録を、影・地表・ナナイト・半透明・ほかに分けて表にする（仕様書 20.03.03・DEC-448）。

使い方：python -I Tools/bench_gpu.py [エンジンの CSV] [場面の json]
  省くと Work/CombatProto/bench_gpu.csv と bench_gpu_scene.json を読む。ふだんは Tools/bench_gpu.bat が、記録してからこれを呼ぶ。
  結果は Work/CombatProto/bench_gpu_latest.json（CSV を渡したときは、その隣の「CSV の名前_summary.json」）と、画面の表。

CSV は、エンジンの記録（FCsvProfiler。UE 5.8 で確かめた）。1 行が 1 コマで、「GPU/仕事の名前」の列は、中に入った別の仕事を除いた、その仕事だけの時間（ms）。
だから、足すとグラフィックスの列に並んだ仕事の合計になる。どの仕事の時間を何と呼ぶかは GROUPS だけで決め、知らない名前は「ほか」に入れる。
合否は付けない。終わりの番号：0 表にした／2 使える記録が無い（ゲームが場面を測り終えていないときも）。
"""
import json
import math
import os
import sys

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FOLDER = os.path.join(PROJECT, 'Work', 'CombatProto')

# (鍵, 表の名前, 仕事の名前)。名前はエンジンの Renderer にある物（DECLARE_GPU_STAT・DEFINE_GPU_STAT）。
# 地表だけ・植生だけの列は、エンジンに無い。地形はナナイトでないので Basepass に入るが、人物などナナイトでない物も同じ列に入る。
# 植生は、モデルの設定によって、ナナイトの列か Basepass の列に入る（手引き 16 の 6 節）。
GROUPS = [
    ('shadow', '影', ('ShadowDepths', 'ShadowProjection', 'CapsuleShadows', 'DistanceFieldShadows', 'ShadowsDenoiser',
                     'VolumetricCloudShadow', 'HeterogeneousVolumeShadowsStat', 'VolumetricShadowMask')),
    ('ground_mixed', '地表＋ナナイトでない物', ('Prepass', 'Basepass')),
    ('nanite_mixed', 'ナナイトの物', ('NaniteVisBuffer', 'NanitePrimeHZB', 'NaniteBasePass', 'NaniteVoxel', 'NaniteStreaming', 'NaniteReadback')),
    ('translucent', '半透明', ('Translucency', 'TranslucentLighting', 'Distortion', 'FrontLayerTranslucencyGBuffer',
                            'RayTracedTranslucency', 'RayTracingTranslucency', 'MegaLightsFrontLayerTranslucency')),
]
OTHER = ('other', 'ほか')
# これが 1 つも無ければ、エンジンの名前が変わったと疑う。
CORE_NAMES = ('ShadowDepths', 'Basepass', 'NaniteVisBuffer', 'Translucency')
GROUP_OF = {name.lower(): key for key, _, names in GROUPS for name in names}
LABELS = dict([(key, label) for key, label, _ in GROUPS] + [OTHER])
THREADS = [('frame', 'FrameTime', '1 コマ'), ('gameThread', 'GameThreadTime', 'GameThread'), ('renderThread', 'RenderThreadTime', 'RenderThread'),
           ('rhiThread', 'RHIThreadTime', 'RHI'), ('gpu', 'GPUTime', 'GPU')]
GPU_PREFIX = 'gpu/'
MATCH_TOLERANCE = 0.05  # GPU の全体の時間と、仕事の合計の差がこの割合までなら「合う」【仮】
RECORDING_IS_HEAVY = 'GPU の内訳を取る記録が重いので、合否を付けない'  # ゲームがふだん書く理由（EvsBenchRun.h の GpuNotJudgedReason）。表の 1 行目と同じ中身なので、くり返さない
SEPARATION_NOTE = '地表だけ・植生だけの時間は、この記録では分けられない（エンジンの仕事の名前が、物の種類ではなく描き方ごとのため）'


class RecordError(Exception):
    """使える記録が無い。"""


def number(text):
    try:
        value = float(text)
    except ValueError:
        return 0.0
    return value if math.isfinite(value) else 0.0


def read_csv(text):
    """(列の名前の並び, コマごとの数の並び, 記録の条件) を返す。

    途中で新しい列が増えると右に足されるので、後ろの見出しの行が正しい。早い行は短いことがあり、足りない所は 0 とみなす。
    """
    header, rows, meta = None, [], {}
    for line in text.splitlines():
        cells = line.split(',')
        if cells[0] == 'EVENTS':
            header = cells
        elif cells[0].startswith('['):
            for key, value in zip(cells[0::2], cells[1::2]):
                meta.setdefault(key.strip('[]').lower(), value)
            meta['complete'] = True   # 条件の行は、記録を閉じるときに書かれる。無ければ、途中で切れた記録
            meta['oneQueue'] = '-disableasynccompute' in line.lower()   # 起動の引数に、値の中の「,」があっても見つかるように
        elif len(cells) > 1:
            rows.append(cells)
    if not header:
        raise RecordError('見出しの行が無い（途中で落ちたか、記録ではない）')
    longest = len(header)
    values = [[number(cell) for cell in row[1:longest]] + [0.0] * (longest - len(row)) for row in rows]
    return header[1:], values, meta


def percentile(values, percent):
    """ゲーム側の EvsPerf::Percentile と同じ数え方。"""
    ordered = sorted(values)
    if not ordered:
        return 0.0
    return ordered[max(1, min(len(ordered), math.ceil(percent * len(ordered) / 100.0))) - 1]


def stats(values):
    if not values:
        return {'meanMs': 0.0, 'p95Ms': 0.0, 'maxMs': 0.0}
    return {'meanMs': round(sum(values) / len(values), 3), 'p95Ms': round(percentile(values, 95.0), 3), 'maxMs': round(max(values), 3)}


def summarize(names, rows, meta=None):
    lower = [name.lower() for name in names]
    works = [(index, names[index][len(GPU_PREFIX):]) for index, name in enumerate(lower) if name.startswith(GPU_PREFIX)]
    if not works:
        raise RecordError('GPU の仕事ごとの列が無い（r.GPUCsvStatsEnabled が効いていないか、描画なし）')
    column = {key: lower.index(name.lower()) for key, name, _ in THREADS if name.lower() in lower}
    if 'gpu' not in column:
        raise RecordError('GPU の全体の時間の列（GPUTime）が無い')

    # 始めと終わりの数コマは、GPU の結果がまだ届いていない。0 を混ぜると平均が下がるので外す。
    frames = []
    for number_in_csv, row in enumerate(rows):
        if sum(row[index] for index, _ in works) > 0.0 and row[column['gpu']] > 0.0:
            frames.append((number_in_csv, row))
    if not frames:
        raise RecordError('GPU の時間が入ったコマが無い')

    grouped = []
    for _, row in frames:
        sums = dict.fromkeys(LABELS, 0.0)
        for index, name in works:
            sums[GROUP_OF.get(name.lower(), OTHER[0])] += row[index]
        grouped.append(sums)
    totals = [sum(sums.values()) for sums in grouped]
    gpu = [row[column['gpu']] for _, row in frames]
    gpu_mean, sum_mean = sum(gpu) / len(gpu), sum(totals) / len(totals)

    works_out = []
    for index, name in works:
        item = stats([row[index] for _, row in frames])
        works_out.append(dict(name=name, group=GROUP_OF.get(name.lower(), OTHER[0]), **item))
    works_out.sort(key=lambda item: (-item['meanMs'], item['name']))
    seen = {name.lower() for _, name in works}

    def frame_line(position):
        number_in_csv, row = frames[position]
        line = {'frame': number_in_csv}
        line.update({key + 'Ms': round(row[index], 3) for key, index in column.items()})
        line['groups'] = {key: round(value, 3) for key, value in grouped[position].items()}
        return line

    heaviest = sorted(range(len(frames)), key=lambda position: (-gpu[position], position))[:5]
    keep = ('engineversion', 'platform', 'config', 'cpu', 'gpu', 'gpudriver', 'rhiname', 'shaderplatform', 'vsyncenabled')
    return {
        'judged': False,
        'complete': bool((meta or {}).get('complete')),
        'frames': len(frames),
        'skippedFrames': len(rows) - len(frames),
        'threads': {key: stats([row[index] for _, row in frames]) for key, index in column.items()},
        'groups': {key: dict(label=label, share=round(sum(sums[key] for sums in grouped) / sum(totals), 4), **stats([sums[key] for sums in grouped]))
                   for key, label in LABELS.items()},
        'groupSum': stats(totals),
        'gpuMinusGroupSumMs': round(gpu_mean - sum_mean, 3),
        'sumMatches': abs(gpu_mean - sum_mean) <= gpu_mean * MATCH_TOLERANCE,
        'missingCoreNames': [name for name in CORE_NAMES if name.lower() not in seen],
        'separation': SEPARATION_NOTE,
        'works': works_out,
        'heaviestFrames': [frame_line(position) for position in heaviest],
        'oneQueue': bool((meta or {}).get('oneQueue')),
        'csv': {key: value for key, value in (meta or {}).items() if key in keep},
    }


def table(summary):
    """画面に出す行。"""
    scene = summary.get('scene') or {}
    lines = ['GPU の時間の内訳：%s・%d コマ（合否は付けない。記録の分だけ、ふだんより重い）' % (scene.get('scene', '場面の記録なし'), summary['frames'])]

    def line(label, item, tail=''):
        lines.append('  平均 %6.2f ms・95%% の境 %6.2f ms  %s%s' % (item['meanMs'], item['p95Ms'], label, tail))

    if not summary['complete']:
        lines.append('  記録が途中で切れている。始めの列だけで作った表なので、当てにしない')
    if scene.get('whyNotJudged') and scene['whyNotJudged'] != RECORDING_IS_HEAVY:
        lines.append('  ゲームからの知らせ：%s' % scene['whyNotJudged'])
    if scene.get('stoppedEarly'):
        lines.append('  途中で測るのをやめた：%s' % scene['stoppedEarly'])
    if summary['oneQueue']:
        lines.append('  同時の計算を止めた回（-DisableAsyncCompute）。ふだんの回とは条件が違う')
    for key, _, label in THREADS:
        if key in summary['threads']:
            line(label, summary['threads'][key])
    lines.append('  GPU の内訳')
    for key, label in LABELS.items():
        line(label, summary['groups'][key], '（%.0f%%）' % (summary['groups'][key]['share'] * 100.0))
    others = [item for item in summary['works'] if item['group'] == OTHER[0]][:3]
    lines.append('  ほかの中の大きい物：' + '、'.join('%s %.2f ms' % (item['name'], item['meanMs']) for item in others))
    lines.append('  内訳の合計 %.2f ms・GPU の全体との差 %+.2f ms：%s' % (
        summary['groupSum']['meanMs'], summary['gpuMinusGroupSumMs'],
        '合う' if summary['sumMatches'] else '合わない。別の列で同時に進む計算か、待ちの分が入っている。内訳は目安として見る'))
    if summary['missingCoreNames']:
        lines.append('  見つからない仕事：%s（使っていないか、エンジンの版で名前が変わった）' % '、'.join(summary['missingCoreNames']))
    lines.append('  ' + SEPARATION_NOTE)
    return lines


def load_scene(path):
    """場面と条件。ゲームは場面を測り終えたときだけ条件（condition）を書くので、無ければ測り終えていない。"""
    try:
        with open(path, encoding='utf-8-sig') as f:
            record = json.load(f)
    except (OSError, ValueError):
        raise RecordError('場面の記録が無い（ゲームが場面を測り終える前に終わった）')
    condition = record.get('condition') if isinstance(record, dict) else None
    if not isinstance(condition, dict):
        reason = record.get('whyNotJudged') if isinstance(record, dict) else None
        raise RecordError('ゲームが場面を測り終えていない：%s' % (reason or '理由の記録なし'))
    out = {key: value for key, value in condition.items() if key != 'note'}
    out.update({key: record[key] for key in ('screenWidth', 'screenHeight', 'spawnedAllies', 'spawnedEnemies', 'measuredSeconds',
                                             'stoppedEarly', 'whyNotJudged') if key in record})
    return out


def main(argv):
    if len(argv) > 2:
        print(__doc__)
        return 2
    csv_path = argv[0] if argv else os.path.join(FOLDER, 'bench_gpu.csv')
    scene_path = argv[1] if len(argv) > 1 else None if argv else os.path.join(FOLDER, 'bench_gpu_scene.json')
    out_path = os.path.splitext(csv_path)[0] + '_summary.json' if argv else os.path.join(FOLDER, 'bench_gpu_latest.json')
    try:
        # 場面の記録を先に見る。測る前に止めた回は CSV が無く、止めた理由は場面の記録にだけある。
        scene = load_scene(scene_path) if scene_path else None
        with open(csv_path, encoding='utf-8-sig', errors='replace') as f:
            summary = summarize(*read_csv(f.read()))
        summary['scene'] = scene
    except OSError:
        print('表にできない：%s が無い（途中で落ちたか、記録していない）' % csv_path)
        return 2
    except RecordError as error:
        print('表にできない：%s' % error)
        return 2
    with open(out_path, 'w', encoding='utf-8') as f:
        json.dump(summary, f, ensure_ascii=False, indent=2)
    for text in table(summary):
        print(text)
    return 0


if __name__ == '__main__':
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    sys.exit(main(sys.argv[1:]))
