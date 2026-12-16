"""RingCheckの以前のUE記録に含まれる幹と初期塗装から、個体編集の再現性を検査する。"""
from pathlib import Path
import ast,json
root=Path(__file__).resolve().parents[2]
from forest_floor import clusters
from forest_edits import plan,stamp,observe,matches
from paint_masks import PaintState
from collections import Counter
log=(root/'Work/Screens/Forest/Reopened/report.txt').read_text(encoding='utf8').splitlines()
trees=ast.literal_eval(next(line for line in log if line.startswith('幹 ')).split(' ',2)[2])
expected=ast.literal_eval(next(line for line in log if line.startswith('林床の再照合 ')).split(' ',2)[2])
state=PaintState.restore(json.loads((root/'Tools/Chapter01Art/Registration/W1PaintState.json').read_text(encoding='utf-8-sig'))['data'])
def generate(layers):
    return clusters(state.geometry,layers,trees)
base,_,_=plan(None,generate(state.applied))
assert Counter('SM_'+v[0] for v in base.values())==expected
auto={k:[key,100*x,100*y,0.,0.,0.,0.,1.,size,size,size] for k,(key,x,y,size,yaw) in base.items()}
record=stamp(auto,[],[])
rows=list(auto.values())
moved=list(rows[0]); moved[1]+=10.
added=list(rows[1]); added[2]-=20.
live=[moved,added,*rows[3:]]
edit=observe(record,live)
assert matches(edit,live)
layers={k:bytearray(v) for k,v in state.applied.items()}
geo=state.geometry
w,h=geo['size']
for i in range(w*h):
    x,y=geo['origin'][0]+(i%w)*geo['spacing'],geo['origin'][1]+(i//w)*geo['spacing']
    if (x+943)**2+(y+3012)**2<=25:layers['Trail'][i]=255
changed,manual,removed=plan(edit,generate(layers))
assert 0<len(changed)<len(base)-3
new=stamp({k:auto[k] for k in changed},removed,manual)
restored,manual,removed=plan(json.loads(json.dumps(new)),generate(state.applied))
assert list(restored)==list(base)[3:] and manual==[moved,added]
result=dict(幹=len(trees),自動配置の初期値=len(base),道を塗った後=len(changed),
            道を消した後=len(restored),手で移動した個体=len(manual),移動元と削除位置=len(removed),
            配置記録の試算バイト=len(json.dumps(record)),条件='実際の平面座標と塗装値を利用。高さと回転は試験用。UE保存は対象外。')
print(json.dumps(result,ensure_ascii=False,indent=2))
