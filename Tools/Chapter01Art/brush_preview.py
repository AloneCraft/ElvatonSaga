"""検証コピーで標準のLandscape Paintの結果を読み、手塗り用の補助配置を更新する。"""
import json
from pathlib import Path
from time import monotonic
from ground_apply import measure
from paint_masks import PaintState,plant_baseline,unpack
from paint_details import build,difference,painted,observed_details


class Session:
    def __init__(self,base,excluded,occupied,*,watch_paint=False):
        self.base=self.state=base
        self.excluded=excluded
        self.occupied=occupied
        self.pending=None
        self.watch_paint=watch_paint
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
        if patch.changed or self.watch_paint:apply(points,patch)
        self.state,self.points,self.pending=revised,points,None
        return patch


def preview_lab(u):
    lab=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
    if lab.parts[-3:]!=('Work','Scratch','PaintLab') or '-evsbrushpreview' not in u.SystemLibrary.get_command_line().lower().split():
        raise RuntimeError('手塗りプレビューを明示した検証コピーでのみ使用できます')
    return lab


def attach():
    import unreal as u
    from brush_tiles import check,name,occupied,seat_batches
    from ground_editor import GroundEditor
    from pcg_groundcover import (LAYERS as cover_layers, candidates, chapter_patches, chapter_reservations,
                                patch_candidates, placement_tiles, saved_actors as cover_actors,
                                tree_positions, update as cover)
    import upper_grove as grove
    lab=preview_lab(u)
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
    reader=GroundEditor(land,lab/'Ground.dll','Layer',read_only=True)
    watch_floor=bool(cover_actors(u,actors)) or saved.get('pcg_groundcover',False)
    watch_meadow=bool(cover_actors(u,actors,patch=True)) or saved.get('pcg_meadow',False)
    groves=[grove.GROVES[key] for key,enabled in grove.active(u,actors,saved).items() if enabled]
    session=Session(base,excluded,occupied(u,actors),watch_paint=watch_floor or watch_meadow or bool(groves))
    check(u,actors,session.points)
    original=session.points.copy()
    previews={}
    obscured={}
    reserved=chapter_reservations(lab.parents[2]/'Tools/Chapter01Art/Registration') if watch_floor else ()
    anchors=list(tree_positions(u,actors,base.geometry)) if watch_floor else ()
    patches=chapter_patches() if watch_meadow else ()
    if watch_floor:
        cover(u,world,actors,base.geometry,base.applied,excluded,reserved,u.log,verify=True)
    if watch_meadow:
        cover(u,world,actors,base.geometry,base.applied,excluded,(),u.log,verify=True,patches=patches)
    original_grove={}
    if groves:
        grove_inputs=grove.inputs(lab,lab.parents[2]/'Tools/Chapter01Art/Registration',base.geometry)
    for spec in groves:
        grove.update(u,world,actors,base.geometry,base.applied,*grove_inputs,
                     lambda *items:u.log(' '.join(map(str,items))),verify=True,grove=spec)
        original_grove[spec]=grove.layout(u,world,actors,base.geometry,base.applied,*grove_inputs,grove=spec)
    current_grove=original_grove

    def cover_layout(layers):
        layout={}
        if watch_floor:
            layout.update(placement_tiles(candidates(base.geometry,layers,excluded,anchors,reserved)))
        if watch_meadow:
            layout.update(placement_tiles(patch_candidates(base.geometry,layers,excluded,patches),patch=True))
        return layout

    original_cover=current_cover=cover_layout(base.applied)

    def clear(block):
        handles=previews.get(block,[])
        while handles:
            reader.remove_preview(handles[-1])
            handles.pop()
        previews.pop(block,None)
        if block in obscured:
            actor,hidden=obscured.pop(block)
            if u.SystemLibrary.is_valid(actor):
                actor.set_is_temporarily_hidden_in_editor(hidden)

    def close():
        for block in set(previews)|set(obscured):
            clear(block)

    def read():
        if ue.get_editor_world()!=world or not u.SystemLibrary.is_valid(land):
            raise RuntimeError('地図の変更を検出')
        if ue.get_game_world() is not None:raise RuntimeError('ゲーム中の更新を停止')
        return measure(reader,saved['rect'],base.applied)
    if read()!=base.applied:raise RuntimeError('地図と塗装の記録に差があります。先に手編集を退避してください')
    def log(*args):u.log(' '.join(map(str,args)))
    def apply(points,patch):
        nonlocal current_cover,current_grove
        observed=read()
        if observed!=session.pending:raise RuntimeError('配置中に筆跡が変化しました')
        actors=api.get_all_level_actors()
        existing_tiles=check(u,actors,original) if patch.changed else {}
        saved_tiles={block:actor for block in patch.changed if (actor:=existing_tiles.get(name(block)))}
        changed={block:points.get(block,()) for block in patch.changed if points.get(block)!=original.get(block)}
        prepared=seat_batches(u,world,actors,changed)
        cover_changed=set()
        following=current_cover
        following_grove=current_grove.copy()
        if session.watch_paint and any(observed[key]!=session.state.applied[key] for key in cover_layers):
            following=cover_layout(observed)
            cover_changed={key for key in current_cover.keys()|following.keys() if current_cover.get(key)!=following.get(key)}
            if cover_changed:
                if watch_floor:saved_tiles.update(cover_actors(u,actors))
                if watch_meadow:saved_tiles.update(cover_actors(u,actors,patch=True))
                replacement={key:following.get(key,()) for key in cover_changed
                             if following.get(key)!=original_cover.get(key)}
                prepared.update(seat_batches(u,world,actors,replacement,height_range_cm=(120000,-20000)))
        for spec in groves:
            if not grove.affected(base.geometry,session.state.applied,observed,grove=spec):
                continue
            following_grove[spec]=grove.layout(u,world,actors,base.geometry,observed,*grove_inputs,grove=spec)
            if following_grove[spec]!=current_grove[spec]:
                cover_changed.add(spec.label)
                actor=grove.owner(u,actors,grove=spec)
                if actor:
                    saved_tiles[spec.label]=actor
                if following_grove[spec]!=original_grove[spec]:
                    prepared.update(seat_batches(u,world,actors,{spec.label:following_grove[spec]},
                                                 resolve_mesh=grove.mesh_for))
        created={}
        try:
            for block,batches in prepared.items():
                created[block]=[]
                for mesh,transforms in batches:
                    created[block].append(reader.add_preview(mesh,transforms))
        except Exception:
            for handles in created.values():
                for handle in handles:
                    reader.remove_preview(handle)
            raise
        for block in set(patch.changed)|cover_changed:
            clear(block)
            if block in created:
                previews[block]=created[block]
                actor=saved_tiles.get(block)
                if actor:
                    obscured[block]=(actor,actor.is_temporarily_hidden_in_editor())
                    actor.set_is_temporarily_hidden_in_editor(True)
        current_cover=following
        current_grove=following_grove
        log('変更区画',len(patch.changed),'群落・林床',len(cover_changed))
    def refresh():
        return session.sample(read(),apply)
    return session,refresh,close


_handle=None
_active=None

def stop():
    import unreal as u
    global _handle,_active
    if _handle is not None:u.unregister_slate_post_tick_callback(_handle)
    active=_active
    _handle=_active=None
    if active is not None:active[1]()

def start(interval=.35):
    import unreal as u
    import traceback
    global _handle,_active
    if _handle is not None:raise RuntimeError('すでに動作中です')
    if not .1<=interval<=10:raise ValueError(interval)
    session,refresh,close=attach()
    next_time=monotonic()
    refreshing=False
    def tick(dt):
        nonlocal next_time,refreshing
        if refreshing or monotonic()<next_time:return
        # UEの処理中にSlateから再び呼ばれても、一つの変更を二度反映しない。
        refreshing=True
        try:
            refresh()
            next_time=monotonic()+interval
        except Exception:
            stop()
            u.log_error(traceback.format_exc())
        finally:
            refreshing=False
    _handle=u.register_slate_post_tick_callback(tick)
    _active=(session,close)
    return session


def save():
    """検証用W1で、塗装と立体物を同じ保存操作で確定する。"""
    import unreal as u
    from shutil import copyfile
    from tempfile import mkdtemp
    from brush_tiles import update
    from forest_floor import LABELS,checkpoint as forest_checkpoint,fingerprint,require_history
    from ground_checkpoint import checkpoint
    from ground_editor import GroundEditor
    from pcg_groundcover import LAYERS as cover_layers, chapter_patches, chapter_reservations, saved_actors, update as cover
    import river_stone_bars as stone_bars
    import upper_grove as grove

    lab=preview_lab(u)
    ue=u.get_editor_subsystem(u.UnrealEditorSubsystem)
    world=ue.get_editor_world()
    if world is None or world.get_name()!='L_EvsWorld_W1' or ue.get_game_world() is not None:
        raise RuntimeError('検証用のW1を編集モードで開いてください')
    state_path=lab/'chapter-state.json'
    map_path=lab/'Content/Evs/Maps/L_EvsWorld_W1.umap'
    saved=json.loads(state_path.read_text(encoding='utf-8-sig'))
    state=PaintState.restore(saved['data'])
    excluded=unpack(saved['brush_exclude'])
    stop()
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    actors=api.get_all_level_actors()
    has_cover=bool(saved_actors(u,actors)) or saved.get('pcg_groundcover',False)
    has_meadow=bool(saved_actors(u,actors,patch=True)) or saved.get('pcg_meadow',False)
    watched=grove.active(u,actors,saved)
    groves=[grove.GROVES[key] for key,enabled in watched.items() if enabled]
    has_stone_bars=bool(stone_bars.owner(u,actors)) or saved.get('river_stone_bars',False)
    import town_fields
    has_fields=bool(town_fields.owned_actors(actors)) or saved.get('village_fields',False)
    if has_fields:
        town_fields.verify(u,actors)
    import river_margin
    has_margin=bool(river_margin.owner(actors)) or saved.get('river_margin',False)
    if has_margin:
        margin_mask=river_margin.mask(excluded,state.manual)
        river_margin.verify(u,actors,state.geometry,state.applied,margin_mask)
    if has_cover:
        registry=lab.parents[2]/'Tools/Chapter01Art/Registration'
        reserved=chapter_reservations(registry)
        cover(u,world,actors,state.geometry,state.applied,excluded,reserved,u.log,verify=True)
    if has_meadow:
        cover(u,world,actors,state.geometry,state.applied,excluded,(),u.log,verify=True,patches=chapter_patches())
    def log(*items):u.log(' '.join(map(str,items)))
    if groves:
        grove_inputs=grove.inputs(lab,lab.parents[2]/'Tools/Chapter01Art/Registration',state.geometry)
    for spec in groves:
        grove.update(u,world,actors,state.geometry,state.applied,*grove_inputs,log,verify=True,grove=spec)
    if has_stone_bars:
        stone_excluded=stone_bars.exclusion(lab,lab.parents[2]/'Tools/Chapter01Art/Registration',state.geometry)
        stone_bars.update(u,world,actors,state.geometry,state.applied,stone_excluded,log,verify=True)
    land,=[a for a in actors if isinstance(a,u.Landscape)]
    reader=GroundEditor(land,lab/'Ground.dll','Layer',read_only=True)
    forest_actors=[a for a in actors if a.get_actor_label() in LABELS]
    old_forest=saved.get('forest')
    if old_forest is None:
        require_history(u,forest_actors)
        forest=None
    else:
        forest=forest_checkpoint(u,actors,old_forest)

    backups=lab/'Work/Scratch/BrushSaves'
    backups.mkdir(parents=True,exist_ok=True)
    backup=Path(mkdtemp(prefix='W1-',dir=backups))
    copyfile(map_path,backup/map_path.name)
    copyfile(state_path,backup/state_path.name)
    u.log('保存前の地図と塗装の退避先 '+str(backup))
    pending=backup/'edited.json'
    rect=saved['rect']
    edited=checkpoint(reader,rect,state,pending,forest,saved['brush_exclude'],saved['brush_cells'],
                      plants=plant_baseline(state,saved),pcg_groundcover=has_cover,pcg_meadow=has_meadow,
                      river_stone_bars=has_stone_bars,village_fields=has_fields,river_margin=has_margin,**watched)
    record=json.loads(pending.read_text(encoding='utf8'))
    detail=painted(edited,enabled=unpack(record['brush_cells']))
    update(u,world,actors,detail,excluded,print)
    if any(state.applied[key]!=edited.applied[key] for key in cover_layers):
        if has_cover:
            cover(u,world,api.get_all_level_actors(),edited.geometry,edited.applied,excluded,reserved,u.log)
        if has_meadow:
            cover(u,world,api.get_all_level_actors(),edited.geometry,edited.applied,excluded,(),u.log,patches=chapter_patches())
    for spec in groves:
        if grove.affected(state.geometry,state.applied,edited.applied,grove=spec):
            grove.update(u,world,api.get_all_level_actors(),edited.geometry,edited.applied,*grove_inputs,log,grove=spec)
    if has_stone_bars and stone_bars.affected(state.geometry,state.applied,edited.applied):
        stone_bars.update(u,world,api.get_all_level_actors(),edited.geometry,edited.applied,stone_excluded,log)
    if has_margin:
        new_mask=river_margin.mask(excluded,edited.manual)
        if list(river_margin.points(state.geometry,state.applied,margin_mask))!=list(
                river_margin.points(edited.geometry,edited.applied,new_mask)):
            river_margin.install(u,world,api.get_all_level_actors(),edited.geometry,edited.applied,new_mask,replace=True)
    if ue.get_editor_world()!=world or measure(reader,rect,edited.applied)!=edited.applied:
        raise RuntimeError('保存前に地図か塗装が変化しました。退避先 '+str(backup))
    old_tags=[]
    try:
        if forest!=old_forest:
            for actor in forest_actors:
                original=list(actor.get_editor_property('tags'))
                old_tags.append((actor,original))
                tags=[tag for tag in original if not str(tag).startswith(('EvsForestState_','EvsLayout_'))]
                tags.extend((u.Name(fingerprint(u,actor)),u.Name('EvsForestState_'+forest['digest'])))
                actor.set_editor_property('tags',tags)
        if '-evsbakeshinglegrass' in u.SystemLibrary.get_command_line().lower().split():
            from shingle_bands import apply_to_map as shingle_bands
            from trail_grass import VERGE
            grass_layers=('Riverbed','Trail','ForestFloor','BankGrowth')
            if u.EditorAssetLibrary.does_asset_exist('/Game/Evs/Art/Ground/GT_'+VERGE):
                grass_layers+=('Meadow',)
            if any(state.applied[name]!=edited.applied[name] for name in grass_layers):
                shingle_bands(u,api.get_all_level_actors(),lab,log)
                if measure(reader,rect,edited.applied)!=edited.applied:
                    raise RuntimeError('地表の補助配置を再生成した後で塗装が変化しました。退避先 '+str(backup))
        if not u.get_editor_subsystem(u.LevelEditorSubsystem).save_current_level():
            raise RuntimeError('地図を保存できません。退避先 '+str(backup))
    except Exception:
        for actor,original in old_tags:
            actor.set_editor_property('tags',original)
        raise
    pending.replace(state_path)
    u.log('塗装と補助配置を保存しました。退避先 '+str(backup))
    return backup


def install_menu():
    """検証用エディターのツールメニューから、標準ブラシに連動する配置を扱う。"""
    import unreal as u

    preview_lab(u)
    menus=u.ToolMenus.get()
    tools=menus.find_menu('LevelEditor.MainMenu.Tools')
    if not tools:
        raise RuntimeError('レベルエディターのツールメニューを開けません')
    owner='ElvatonSaga.Chapter01Brush'
    menus.unregister_owner_by_name(owner)
    section='EvsChapter01Brush'
    tools.add_section(section,'第1章の地表編集')
    actions=(
        ('start','補助配置のプレビューを開始','標準のLandscape Paintに草木と川石の配置を追従させます。'),
        ('save','塗装と補助配置を保存','検証用のW1を保存します。保存前の地図と塗装記録は退避します。'),
        ('stop','プレビューを終了','塗装を編集レイヤーに残し、一時表示だけを終了します。'),
    )
    for action,label,tooltip in actions:
        entry=u.ToolMenuEntryExtensions.init_menu_entry(
            owner,section+'_'+action,label,tooltip,u.ToolMenuStringCommandType.PYTHON,
            'None',f'import brush_preview; brush_preview.{action}()',
        )
        tools.add_menu_entry(section,entry)
    menus.refresh_menu_widget('LevelEditor.MainMenu.Tools')
