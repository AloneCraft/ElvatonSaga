"""検証コピーで標準のLandscape Paintの結果を読み、手塗り用の補助配置を更新する。"""
import json
from pathlib import Path
from time import monotonic
from ground_apply import measure
from paint_masks import PaintState,unpack
from paint_details import build,difference,painted,observed_details


class Session:
    def __init__(self,base,excluded,occupied):
        self.base=self.state=base
        self.excluded=excluded
        self.occupied=occupied
        self.pending=None
        self.points=build(base,excluded,occupied)

    def sample(self,observed,apply):
        # 途中の筆跡やアンドゥの中間状態を反映しない。同じ結果を連続して読めたら処理する。
        if observed==self.state.applied:
            self.pending=None
            return None
        if self.pending!=observed:
            self.pending=observed.copy()
            return None

        revised=observed_details(self.base,self.state,observed)
        patch=difference(self.state,revised,self.excluded,self.occupied)
        points=self.points.copy()
        for key in patch.changed:points.pop(key,None)
        points.update(patch.following)
        if patch.changed:apply(points,patch)
        self.state,self.points,self.pending=revised,points,None
        return patch


def attach():
    import unreal as u
    from brush_tiles import check,occupied,sync
    from ground_editor import GroundEditor
    lab=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
    if lab.parts[-3:]!=('Work','Scratch','PaintLab') or '-evsbrushpreview' not in u.SystemLibrary.get_command_line().lower().split():
        raise RuntimeError('手塗りプレビューを明示した検証コピーでのみ使用できます')
    saved=json.loads((lab/'chapter-state.json').read_text(encoding='utf-8-sig'))
    base=PaintState.restore(saved['data'])
    excluded=unpack(saved['brush_exclude'])
    base=painted(base,enabled=unpack(saved['brush_cells']))
    ue=u.get_editor_subsystem(u.UnrealEditorSubsystem)
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    world=ue.get_editor_world()
    if world.get_name()!='L_EvsWorld_W1':raise RuntimeError('W1を開いてください')
    actors=api.get_all_level_actors()
    land,=[a for a in actors if isinstance(a,u.Landscape)]
    layer=next(e for e in land.get_edit_layers_bp() if e.get_class().get_name()=='LandscapeEditLayer')
    reader=GroundEditor(land,lab/'Ground.dll',str(layer.get_name_bp()),read_only=True)
    session=Session(base,excluded,occupied(u,actors))
    check(u,actors,session.points)
    def read():
        if ue.get_editor_world()!=world or not u.SystemLibrary.is_valid(land):
            raise RuntimeError('地図の変更を検出')
        if ue.get_game_world() is not None:raise RuntimeError('ゲーム中の更新を停止')
        return measure(reader,saved['rect'],base.applied)
    if read()!=base.applied:raise RuntimeError('地図と塗装の記録に差があります。先に手編集を退避してください')
    def log(*args):u.log(' '.join(map(str,args)))
    def apply(points,patch):
        if read()!=session.pending:raise RuntimeError('配置中に筆跡が変化しました')
        actors=api.get_all_level_actors()
        check(u,actors,session.points)
        sync(u,world,actors,base.geometry,points,log)
        log('変更区画',len(patch.changed))
    def refresh():
        return session.sample(read(),apply)
    return session,refresh


_handle=None
_active=None

def stop():
    import unreal as u
    global _handle,_active
    if _handle is not None:u.unregister_slate_post_tick_callback(_handle)
    _handle=_active=None

def start(interval=.35):
    import unreal as u
    import traceback
    global _handle,_active
    if _handle is not None:raise RuntimeError('すでに動作中です')
    if not .1<=interval<=10:raise ValueError(interval)
    session,refresh=attach()
    next_time=monotonic()
    def tick(dt):
        nonlocal next_time
        if monotonic()<next_time:return
        try:
            refresh()
            next_time=monotonic()+interval
        except Exception:
            stop()
            u.log_error(traceback.format_exc())
    _handle=u.register_slate_post_tick_callback(tick)
    _active=session
    return session
