"""検証用の地図を再読込した直後に、保存せず円形の加筆と消去を試す。"""
import json
from ground_apply import apply_checked,measure,plan
from paint_masks import PaintState


def exercise(editor,rect,state,log):
    geo=state.geometry
    original=state.applied
    w,h=geo['size']
    if any(state.manual):
        raise RuntimeError('試験専用の未編集地図が必要です')
    strokes={}
    for name in ('Riverbed','ForestFloor'):
        ink=bytearray(original[name])
        center=max((i for i in range(w*h) if 5<i%w<w-6 and 5<i//w<h-6),key=ink.__getitem__)
        if not ink[center]:raise RuntimeError(name)
        for y in range(-4,5):
            for x in range(-4,5):
                r2=x*x+y*y
                if r2<=16:
                    i=center+y*w+x
                    ink[i]=0 if r2<=4 else round(255*(17-r2)/13)
        strokes[name]=bytes(ink)
        editor.region(name,rect,ink)
    observed=measure(editor,rect,original)
    if observed!={**original,**strokes}:raise RuntimeError('加筆、消去または範囲外の値が不一致')
    expected={i for name,data in strokes.items() for i,v in enumerate(data) if v!=original[name][i]}
    edited,_=plan(geo,observed,original,None,state)
    if not expected or expected!={i for i,v in enumerate(edited.manual) if v}:raise RuntimeError('保護範囲の不一致')
    previous=PaintState.restore(json.loads(json.dumps(edited.export())))
    empty={k:bytes(w*h) for k in original}
    for name,buf in empty.items():editor.region(name,rect,buf)
    restored,conflicts=plan(geo,measure(editor,rect,original),original,None,previous,True)
    if conflicts or restored.applied!=observed:raise RuntimeError('復元に失敗')
    apply_checked(editor,rect,empty,restored)
    apply_checked(editor,rect,observed,state)
    log('円形の試験値を復元し元に戻した。地図は保存しない。変更点数',len(expected))
