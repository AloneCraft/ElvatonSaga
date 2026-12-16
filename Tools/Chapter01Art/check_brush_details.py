"""章の保存済み塗装と実測幹を使った円形の筆跡試験。UEや地図は変更しない。"""
from pathlib import Path
from time import perf_counter
import ast,json
from forest_floor import clusters
from ground_chapter import chapter,read
from paint_details import Occupied,build,painted
from brush_preview import Session
from paint_masks import PaintState
from surface import Surface

def run(root):
    reg=root/'Tools/Chapter01Art/Registration'
    base=PaintState.restore(read(reg/'W1PaintState.json')['data'])
    geo,_,_,excluded=chapter(root,reg,[])
    if base.geometry!=geo:raise ValueError('塗装と地図の範囲が異なる')
    source=(root/'Work/Screens/Forest/Reopened/report.txt').read_text(encoding='utf8').splitlines()
    trees=ast.literal_eval(next(line for line in source if line.startswith('幹 ')).split(' ',2)[2])
    objects=trees+[(x,y) for key,x,y,*_ in clusters(geo,base.applied,trees)
                   if key.startswith(('Mossy','Hovs','Elder'))]
    occupied=Occupied(objects)
    session=Session(painted(base),excluded,occupied)
    observed=base.applied.copy()
    rows=[]
    def stroke(key,center,erase=False):
        layer=Surface(geo)
        layer.weights[:]=observed[key]
        layer.stroke([center],8,2,erase=erase)
        observed[key]=bytes(layer.weights)
    def record(title):
        def accept(points,patch):
            if not patch.changed:raise RuntimeError('変更なし')
        begin=perf_counter()
        session.sample(observed,accept)
        patch=session.sample(observed,accept)
        ms=(perf_counter()-begin)*1000
        full=build(session.state,excluded,occupied)
        if session.points!=full:raise RuntimeError('部分と全体の不一致')
        rows.append(dict(操作=title,更新区画=len(patch.changed) if patch else 0,配置区画=len(full),
                         補助配置=sum(map(len,full.values())),計算時間ms=round(ms,2)))
    stroke('ForestFloor',(-943,-3012))
    record('林地')
    stroke('Riverbed',(-912,-2984))
    stroke('RiverMoisture',(-912,-2984))
    record('川底')
    stroke('Trail',(-943,-3012))
    record('林地に道')
    observed=base.applied.copy()
    record('すべて元に戻す')
    if not rows[0]['補助配置'] or rows[1]['補助配置']<=rows[0]['補助配置'] or rows[2]['補助配置']>=rows[1]['補助配置'] or rows[-1]['補助配置']:
        raise RuntimeError(rows)
    return dict(条件='Pythonの半径8mの筆跡。UE実操作と描画時間を含まない。占有判定は旧W1の樹木・林床の一部。',結果=rows)

if __name__=='__main__':print(json.dumps(run(Path(__file__).resolve().parents[2]),ensure_ascii=False,indent=2))
