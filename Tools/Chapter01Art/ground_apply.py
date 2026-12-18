"""生成直後・編集後・地図再構築後の区別と読み戻し。"""
from paint_masks import PaintState


def measure(editor, rect, keys):
    return {key:editor.region(key, rect) for key in keys}


def plan(geometry, observed, generated, excluded, previous=None, rebuilt=False, *, previous_excluded=None):
    if rebuilt and previous is None:
        raise ValueError("復元元がありません")
    if previous is None:
        if any(any(b) for b in observed.values()):
            raise ValueError("記録のない既存の塗装があるため中断しました")
        return PaintState.start(geometry, generated), []
    if rebuilt:
        if any(any(b) for b in observed.values()):
            raise ValueError("作り直した地図が空ではありません")
        observed=previous.applied
    if previous_excluded is not None:
        if excluded is None or len(excluded)!=len(previous_excluded):
            raise ValueError('前回の配置除外範囲の寸法が一致しません')
        # すでに配置を除外していた場所でも、保存した地表の塗装は有効。
        # 新たに道や建物の除外に入った箇所は、従来どおり利用者に競合を示す。
        excluded=bytes(bool(now and not old) for now,old in zip(excluded,previous_excluded))
    return previous.refresh(geometry,observed,generated,excluded)


def apply_checked(editor,rect,before,state):
    """検証コピーで呼ぶ。不一致時は呼び出し元でもレベルを保存しない。"""
    if measure(editor,rect,before)!=before:
        raise RuntimeError("計画後に塗装が変更されました")
    for key,buf in state.applied.items():
        if buf!=before[key]:
            editor.region(key,rect,buf)
    result=measure(editor,rect,before)
    if result!=state.applied:
        raise RuntimeError("読み戻しの不一致 "+str([k for k in before if result[k]!=state.applied[k]]))
    return result
