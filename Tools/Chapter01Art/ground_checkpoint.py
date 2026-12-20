"""専用コピーの編集値を直前の状態と照合し、再生成用の記録を別名で保存する。"""
import json
from ground_apply import measure,plan,apply_checked
from paint_masks import PaintState


def capture_paint(editor,rect,state):
    if tuple(rect[2:])!=tuple(state.geometry['size']):raise ValueError('記録範囲が異なります')
    observed=measure(editor,rect,state.applied)
    edited,_=plan(state.geometry,observed,state.applied,None,state)
    if observed!=edited.applied or observed!=measure(editor,rect,observed):
        raise RuntimeError('編集値が変わりました')
    return edited


def checkpoint(editor,rect,state,destination,forest=None,brush_exclude=None,brush_cells=None,*,plants=None,
               pcg_groundcover=False,pcg_meadow=False,upper_grove=False,far_bank_grove=False,river_stone_bars=False,
               village_fields=False, river_margin=False, river_driftwood=False, market_rise_grove=False, settlement_meadow=None,
               settlement_groundcover=None, river_debris_profile=None, capture_reaches=None, market_rise_ground=False):
    edited=capture_paint(editor,rect,state)
    record=dict(rect=rect,data=edited.export())
    if plants is not None and plants != edited.applied:
        from paint_masks import pack, validate
        if plants.keys()!=edited.applied.keys():raise ValueError('草木を作った地面の層が一致しません')
        validate(state.geometry,plants)
        record['plant_baseline']={name:pack(data) for name,data in plants.items()}
    if brush_exclude is not None:
        from paint_masks import unpack,validate
        validate(state.geometry,{'exclude':unpack(brush_exclude)})
        from paint_details import painted
        from paint_masks import pack
        record['brush_exclude']=brush_exclude
        record['brush_cells']=pack(painted(edited,state,unpack(brush_cells)).manual)
    if forest is not None:
        from forest_edits import validate
        validate(forest)
        record['forest']=forest
    if pcg_groundcover:
        record['pcg_groundcover']=True
    if pcg_meadow:
        record['pcg_meadow']=True
    if upper_grove:
        record['upper_grove']=True
    if far_bank_grove:
        record['far_bank_grove']=True
    if market_rise_grove:
        record['market_rise_grove']=True
    if market_rise_ground:
        record['market_rise_ground']=True
    if river_stone_bars:
        record['river_stone_bars']=True
    if village_fields:
        record['village_fields']=True
    if settlement_meadow is not None:
        record['settlement_meadow']=settlement_meadow
    if settlement_groundcover is not None:
        record['settlement_groundcover']=settlement_groundcover
    if river_margin:
        record['river_margin']=True
    if river_driftwood:
        record['river_driftwood']=True
    if river_debris_profile is not None:
        record['river_debris_profile']=river_debris_profile
    if capture_reaches is not None:
        record['river_reaches']=capture_reaches(edited)
    verified=PaintState.restore(json.loads(json.dumps(record))['data'])
    if verified!=edited:raise RuntimeError('塗装の記録不一致')
    with destination.open('x',encoding='utf8') as f:
        json.dump(record,f)
    return edited


def trial(editor,rect,state,excluded,destination,log):
    """検証用の筆跡は保存後のメモリだけに作り、再生成試験用の記録以外に残さない。"""
    if any(state.manual):raise RuntimeError('試験は未編集の地図が必要です')
    w,h=state.geometry['size']
    strokes={}
    for name in ('Riverbed','ForestFloor'):
        data=bytearray(state.applied[name])
        chosen=max((i for i in range(len(data)) if not excluded[i] and
                    4<=i%w<w-4 and 4<=i//w<h-4),key=data.__getitem__)
        if not data[chosen]:raise RuntimeError(name)
        for y in range(-3,4):
            for x in range(-3,4):
                rr=x*x+y*y
                i=chosen+y*w+x
                if rr<=9 and not excluded[i]:
                    data[i]=0 if rr<=1 else round((10-rr)*27)
        strokes[name]=bytes(data)
    hand={**state.applied,**strokes}
    for name,data in strokes.items():editor.region(name,rect,data)
    try:
        if measure(editor,rect,hand)!=hand:raise RuntimeError('加筆値が不一致')
        edited=checkpoint(editor,rect,state,destination)
        if not any(edited.manual):raise RuntimeError('筆跡がありません')
        log('作り直し試験の筆跡を別名で保存',sum(edited.manual))
    finally:
        apply_checked(editor,rect,hand,state)
