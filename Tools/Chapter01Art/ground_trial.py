"""PaintLab専用。小範囲の試験、章全体の塗装、手編集の保護と再読込。"""
from pathlib import Path
import sys
import json
import traceback
import unreal as u

lab=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
if lab.parts[-3:]!=('Work','Scratch','PaintLab') or '-unattended' not in u.SystemLibrary.get_command_line().lower():
    raise RuntimeError('検証コピー専用です')
tools=lab.parents[2]/'Tools/Chapter01Art'
sys.path.insert(0,str(tools))
world=u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()
stage='verify' if '-evsreloadcinema' in u.SystemLibrary.get_command_line().lower() else (lab/'phase.txt').read_text(encoding='utf-8-sig').strip()
if stage not in ('small','reload','chapter','refresh','rebuild','verify'):
    raise RuntimeError('試験名が不正です')


def log(*items):
    with (lab/(stage+'.txt')).open('a',encoding='utf8') as f:
        print(*items,file=f)


def slopes(geo):
    """既存当たりの地面法線を利用。建物や障害物の下には新しい草を置かない。"""
    import math
    data=[]
    w,h=geo['size']
    for row in range(h):
        y=100*(geo['origin'][1]+row*geo['spacing'])
        for col in range(w):
            x=100*(geo['origin'][0]+col*geo['spacing'])
            hit=u.SystemLibrary.line_trace_single(world,u.Vector(x,y,90000),u.Vector(x,y,-10000),
                    u.TraceTypeQuery.ECC_VISIBILITY,True,[],u.DrawDebugTrace.NONE,True)
            if not hit:
                data.append(90.)
                continue
            parts=hit.to_tuple()
            actor=parts[9]
            if not isinstance(actor,u.LandscapeProxy):
                data.append(90.)
                continue
            normal=parts[7]
            data.append(math.degrees(math.acos(max(-1.,min(1.,normal.z)))))
    if not any(v<35 for v in data):
        raise RuntimeError('地形法線を取得できません')
    return data


def chapter_tiles(actors,mat,update=False):
    """章の外や他の担当が作った材質には触れない。"""
    old=u.load_asset('/Game/Evs/Art/Morning/M_Chapter_Banks')
    if not old or not mat:
        raise RuntimeError('地表材質がありません')
    tiles=[]
    for actor in actors:
        if not isinstance(actor,u.LandscapeProxy):
            continue
        for c in actor.get_components_by_class(u.LandscapeComponent):
            r,h,_=u.SystemLibrary.get_component_bounds(c)
            if r.x+h.x<-150000 or r.x-h.x>-34000 or r.y+h.y<-363000 or r.y-h.y>-233000:
                continue
            prev=c.get_editor_property('override_material')
            if prev!=mat and (not update or prev!=old):
                raise RuntimeError(('先に美術を再適用してください',c.get_path_name(),str(prev)))
            tiles.append(c)
    if not tiles:
        raise RuntimeError('対象地形がありません')
    if update:
        for c in tiles:
            if c.get_editor_property('override_material')!=mat:
                c.modify()
                c.set_editor_property('override_material',mat)
    log('章の地形区画',len(tiles),mat.get_path_name())


def run():
    from ground_editor import GroundEditor
    from ground_material import build,LAYERS
    from ground_chapter import chapter,read
    from ground_apply import measure,plan,apply_checked
    from paint_masks import PaintState
    from surface import terrain
    if world.get_name()!='L_EvsWorld_W1':
        raise RuntimeError(world.get_name())
    actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
    land,=[o for o in actors if isinstance(o,u.Landscape)]
    edit_layers=land.get_edit_layers_bp()
    log('編集レイヤー',[(str(i.get_name_bp()),i.get_class().get_name()) for i in edit_layers])
    base=next(e for e in edit_layers if e.get_class().get_name()=='LandscapeEditLayer')
    editor=GroundEditor(land,lab/'Ground.dll',str(base.get_name_bp()))
    small=stage in ('small','reload')
    state_path=lab/('small-state.json' if small else 'chapter-state.json')
    if stage in ('reload','verify'):
        saved=read(state_path)
        state=PaintState.restore(saved['data'])
        if '-evsexportpaint' in u.SystemLibrary.get_command_line().lower().split():
            if small or set(LAYERS)!=set(state.applied) or not set(LAYERS)<=set(map(str,land.get_target_layer_names())):
                raise RuntimeError('対象の塗装を確認できません')
            from ground_checkpoint import checkpoint
            saved_geo,saved_rect,_,_=chapter(lab,tools/'Registration',[])
            if saved_geo!=state.geometry or tuple(saved_rect)!=tuple(saved['rect']):
                raise RuntimeError('地図と塗装の範囲が変化しています')
            forest=saved.get('forest')
            if forest is not None:
                from forest_floor import checkpoint as forest_checkpoint
                forest=forest_checkpoint(u,actors,forest)
                log('林床の削除・手配置を退避',len(forest['removed']),len(forest['manual']))
            else:
                from forest_floor import LABELS,require_history
                require_history(u,[a for a in actors if a.get_actor_label() in LABELS])
            exported=checkpoint(editor,saved_rect,state,lab/'paint-export.json',forest,saved.get('brush_exclude'),saved.get('brush_cells'))
            log('手編集を書き出し',sum(exported.manual))
            return
        if measure(editor,saved['rect'],LAYERS)!=state.applied:
            raise RuntimeError('再読込後の重みが不一致')
        if not set(LAYERS)<=set(map(str,land.get_target_layer_names())):
            raise RuntimeError('登録が保存されていません')
        if small:
            log('再読込一致',land.get_editor_property('landscape_material').get_path_name())
        else:
            if '-evsridgefinal' in u.SystemLibrary.get_command_line().lower().split():
                from ridge_tiles import fill
                fill(u,actors,log,verify=True,ridge=True)
            else:
                chapter_tiles(actors,u.load_asset('/Game/Evs/Art/Ground/M_EvsGround'))
            log('再読込一致',saved['rect'],'手編集',sum(state.manual))
            if '-evsinventory' in u.SystemLibrary.get_command_line().lower().split():
                from ground_inventory import inventory
                inventory(u,lab,actors,log)
            if '-evscrags' in u.SystemLibrary.get_command_line().lower().split():
                from ground_crags import apply as crags
                crags(u,world,actors,lab,log)
                actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
            flags=u.SystemLibrary.get_command_line().lower().split()
            if 'brush_exclude' in saved:
                from paint_masks import unpack
                from brush_tiles import update as check_brush
                from paint_details import painted
                detail=painted(state,enabled=unpack(saved['brush_cells']))
                check_brush(u,world,actors,detail,unpack(saved['brush_exclude']),log,verify=True)
            if '-evsriveredge' in flags:
                from river_edge import verify as verify_edge
                verify_edge(u,actors,state.geometry,state.applied,log)
            if '-evsoutcropgroup' in flags:
                from bank_stone import verify as verify_outcrop
                verify_outcrop(u,actors,tools/'Registration',log)
            if '-evsforestfloor' in flags:
                from forest_floor import verify as verify_forest
                verify_forest(u,actors,state.geometry,state.applied,log,saved.get('forest'))
            if '-evslakesave' in flags or '-evslakeverify' in flags:
                from ground_lake import preview
                if '-evslakesave' in flags:
                    if '-evslakeverify' in flags or '-evstestpaint' in flags:raise RuntimeError('湖面試験の指定が重複')
                    preview(u,actors,log,save=True)
                    if '-evsrestorewheel' in flags:
                        from lake_install import apply as restore_wheel
                        restore_wheel(u,actors,log)
                    if not u.get_editor_subsystem(u.LevelEditorSubsystem).save_current_level():
                        raise RuntimeError('水面の保存失敗')
                    log('水面のある地図を保存')
                elif '-evsrestorewheel' in flags:
                    from lake_install import verify as verify_wheel
                    verify_wheel(u,actors,log)
                else:
                    preview(u,actors,log,verify=True)
            if '-evsgravelbands' in u.SystemLibrary.get_command_line().lower().split():
                # 再読込した重みで砂利を作り直し、保存せずに比較する。
                from ground_colony import place
                place(u,lab,world,actors,saved['data']['geometry'],state.applied,tools/'Registration',log)
            if '-evstestpaint' in u.SystemLibrary.get_command_line().lower().split():
                from ground_roundtrip import exercise
                exercise(editor,saved['rect'],state,log)
        return
    g=terrain(read(lab/'WorldData/W1/world.json'))
    p=land.get_actor_location()
    scale=land.get_actor_scale3d()
    if [p.x/100,p.y/100]!=g['origin'] or scale.x!=100*g['spacing'] or scale.y!=scale.x or max(abs(v) for v in land.get_actor_rotation().to_tuple())>1e-5:
        raise RuntimeError('地図と地形の軸が違います')
    trees=[]
    for o in actors:
        if 'VegetationTile' not in o.get_actor_label():
            continue
        for c in o.get_components_by_class(u.InstancedStaticMeshComponent):
            if not c.get_name().startswith('Veg_0'):
                continue
            for i in range(c.get_instance_count()):
                t=c.get_instance_transform(i,True)
                trees.append((t.translation.x/100,t.translation.y/100,max(4.,min(12.,t.scale3d.z))))
    if not trees:
        raise RuntimeError('既存の樹木が見つかりません')
    # 渡し場付近の川を含む範囲。試験用の林床と消去は本番用データに混ぜない。
    bounds=(-964,-3000,-882,-2950) if small else None
    if bounds:
        trees.append((-910,-2970,8))
    geo,rect,generated,excluded=chapter(lab,tools/'Registration',trees,bounds)
    if not small:
        geo,rect,generated,excluded=chapter(lab,tools/'Registration',trees,bounds,slopes(geo))
    log('地形',geo,rect,'木',len(trees),'重み',[(k,len(v)-v.count(0)) for k,v in generated.items()])
    if not all(any(generated[k]) for k in ('ForestFloor','Riverbed')):
        raise RuntimeError('試験範囲に森と川が必要です')
    for name in LAYERS:
        editor.register(name)
    log('登録',land.get_target_layer_names())
    before=measure(editor,rect,LAYERS)
    history={}
    previous=None
    if stage in ('refresh','rebuild'):
        saved=read(state_path)
        if tuple(saved['rect'])!=tuple(rect):
            raise RuntimeError('手修正の記録と現在の範囲が異なります')
        previous=PaintState.restore(saved['data'])
        if 'forest' in saved:
            if '-evsforestfloor' not in cmd:raise RuntimeError('林床の記録があるため -EvsForestFloor が必要です')
            history['forest']=saved['forest']
    elif not small and state_path.exists():
        raise RuntimeError('初回の記録があります。更新か復元を指定してください')
    state,conflicts=plan(geo,before,generated,excluded,previous,stage=='rebuild')
    if conflicts:
        raise RuntimeError(conflicts)
    if small:
        land.set_editor_property('landscape_material',build())
    else:
        if stage=='refresh' and '-evsridgefinal' in u.SystemLibrary.get_command_line().lower().split():
            from ridge_tiles import fill
            fill(u,actors,log,verify=True,ridge=True)
        else:
            mat=build(woodland=True) if stage=='chapter' or '-evsupdatesurface' in u.SystemLibrary.get_command_line().lower() else u.load_asset('/Game/Evs/Art/Ground/M_EvsGround')
            chapter_tiles(actors,mat,True)
        log('保持した手編集',sum(state.manual))
    apply_checked(editor,rect,before,state)
    log('初回読戻し一致')
    if stage in ('refresh','rebuild','chapter') and '-evsgroundmerge' in u.SystemLibrary.get_command_line().lower():
        if '-renderoffscreen' not in u.SystemLibrary.get_command_line().lower():raise RuntimeError('描画が必要です')
        from ground_seat import seat
        seat(u,world,actors,log)
        if '-evsupdatesurface' in u.SystemLibrary.get_command_line().lower():
            from ground_seat import shore
            shore(u,actors,log)
        # nullrhiで保存した編集レイヤーの合成結果を、描画環境で再構築する。
        for key,data in state.applied.items():
            editor.region(key,rect,data)
        if measure(editor,rect,LAYERS)!=state.applied:raise RuntimeError('再合成時に重みが変化')
        log('再合成後の編集値一致')
    if stage in ('refresh','rebuild','chapter') and '-evsdebris' in u.SystemLibrary.get_command_line().lower().split():
        from ground_slide import apply as debris
        debris(u,world,actors,lab,tools/'Registration',log)
        actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
    if stage in ('refresh','rebuild','chapter') and '-evscrags' in u.SystemLibrary.get_command_line().lower().split():
        from ground_crags import apply as crags
        crags(u,world,actors,lab,log)
        actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
    if stage in ('refresh','rebuild','chapter') and '-evscolony' in u.SystemLibrary.get_command_line().lower():
        from ground_colony import place
        place(u,lab,world,actors,geo,state.applied,tools/'Registration',log)
    if stage in ('refresh','rebuild','chapter') and '-evsriveredge' in u.SystemLibrary.get_command_line().lower().split():
        from river_edge import place as place_edge
        actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
        place_edge(u,world,actors,geo,state.applied,log,persist=True)
        actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
    if stage in ('refresh','rebuild','chapter') and '-evsforestfloor' in u.SystemLibrary.get_command_line().lower().split():
        from forest_floor import install as plant_forest,verify as verify_forest
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        track='-evsforestedits' in cmd or 'forest' in history
        plant_forest(u,world,api.get_all_level_actors(),geo,state.applied,log,persist=True,history=history if track else None)
        actors=api.get_all_level_actors()
        verify_forest(u,actors,geo,state.applied,log,history.get('forest'))
    if stage in ('refresh','chapter','rebuild') and '-evswood' in u.SystemLibrary.get_command_line().lower():
        from ground_wood import apply
        apply(u,actors,log)
    if stage in ('refresh','rebuild','chapter') and '-evsoutcrops' in u.SystemLibrary.get_command_line().lower().split():
        from ground_seat import outcrops
        outcrops(u,actors,tools/'Registration',log)
    if stage in ('refresh','rebuild','chapter') and '-evsoutcropgroup' in u.SystemLibrary.get_command_line().lower().split():
        import bank_stone
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        bank_stone.preview(u,world,api.get_all_level_actors(),tools/'Registration',log,False,grouped=True,persist=True)
        actors=api.get_all_level_actors()
        bank_stone.verify(u,actors,tools/'Registration',log)
    if stage in ('refresh','rebuild','chapter') and '-evscascade' in u.SystemLibrary.get_command_line().lower().split():
        from ground_cascade import apply as cascade
        cascade(u,actors,log)
    if stage=='small':
        key='ForestFloor'
        ink=bytearray(generated[key])
        i=ink.index(max(ink))
        ink[i]=0
        editor.region(key,rect,ink)
        hand=measure(editor,rect,LAYERS)
        if hand[key][i]:
            raise RuntimeError('消去が反映されません')
        state,conflicts=plan(geo,hand,generated,excluded,state)
        if not state.manual[i] or state.applied[key][i]:
            raise RuntimeError('消去を保持できません')
        apply_checked(editor,rect,hand,state)
        log('消去保持',i,'競合',conflicts)
    if not small and ('-evspaintdetails' in cmd or (stage in ('refresh','rebuild') and 'brush_exclude' in saved)):
        from brush_tiles import update as paint_details
        from paint_masks import pack,unpack
        from paint_details import painted
        enabled=unpack(saved['brush_cells']) if previous is not None and 'brush_cells' in saved else None
        detail=painted(state,previous,enabled)
        history['brush_cells']=pack(detail.manual)
        actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
        paint_details(u,world,actors,detail,bytes(excluded),log,force=stage=='rebuild')
        history['brush_exclude']=pack(bytes(excluded))
    if '-evsrestorelandscapeart' in u.SystemLibrary.get_command_line().lower().split():
        if stage!='rebuild' or not {'-evsreapply','-evsfreshworld','-evsforestfloor','-evsoutcropgroup','-evsriveredge'}<=set(cmd) or '-evsridgefinal' in cmd:
            raise RuntimeError('地形更新時の復元条件が不一致')
        from ground_lake import preview
        from lake_install import apply as install_wheel
        from ridge_tiles import create as build_ridge
        actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
        preview(u,actors,log,save=True)
        install_wheel(u,actors,log)
        build_ridge(u,world,lab,log)
        if measure(editor,rect,LAYERS)!=state.applied:raise RuntimeError('山肌更新後の塗装差分')
        log('新しい地形から山肌を再生成し、湖と車輪を復元')
    if not small and '-evsridgefinal' in u.SystemLibrary.get_command_line().lower().split():
        from ridge_tiles import fill
        fill(u,actors,log,ridge=True)
    if not u.get_editor_subsystem(u.LevelEditorSubsystem).save_current_level():
        raise RuntimeError('地図の保存失敗')
    pending=state_path.with_suffix('.pending')
    pending.write_text(json.dumps(dict(rect=rect,data=state.export(),**history)),encoding='utf8')
    pending.replace(state_path)
    log('保存済み')
    if stage=='rebuild' and (lab/'trial-strokes.request').is_file():
        from ground_checkpoint import trial
        trial(editor,rect,state,excluded,lab/'trial-strokes.json',log)


capture=False
try:
    cmd=u.SystemLibrary.get_command_line().lower().split()
    if '-evsreapply' in cmd:
        import hashlib,runpy
        flags={'-renderoffscreen','-evsgroundmerge','-evsupdatesurface','-evscolony','-evsleaf','-evswood'}
        if not flags.issubset(cmd) or '-evsreloadcinema' in cmd:
            raise RuntimeError('復元の起動条件が不一致')
        stage='rebuild'
        base_map=lab/'Content/Evs/Maps/L_EvsWorld_W1.umap'
        expected='307bdbd1ae5cad3ab2a5c742fda182008064095bf0ae803fd1d728b94501a871'
        if '-evsfreshworld' in cmd:
            record=json.loads((lab/'fresh-generation.json').read_text(encoding='utf-8-sig'))
            expected=record['map']
            for name,digest in record['inputs'].items():
                file=(lab/name).resolve()
                if not file.is_relative_to(lab) or hashlib.sha256(file.read_bytes()).hexdigest()!=digest:
                    raise RuntimeError('地図生成後に入力が変化 '+name)
            if hashlib.sha256((lab/'generated-backup.umap').read_bytes()).hexdigest()!=expected:
                raise RuntimeError('生成直後の退避地図と不一致')
        if hashlib.sha256(base_map.read_bytes()).hexdigest()!=expected:
            raise RuntimeError('復元対象の生成直後の地図と不一致')
        runpy.run_path(str(lab/'reapply.py'),run_name='evs_reapply_library')['restore_art']()
        log('生成直後の地図に美術を復元、保存前')
    run()
    if stage in ('verify','refresh','rebuild') and '-evscaptureverified' in u.SystemLibrary.get_command_line().lower():
        if '-renderoffscreen' not in u.SystemLibrary.get_command_line().lower():
            raise RuntimeError('再読込と撮影には非表示描画が必要です')
        import runpy
        runpy.run_path(str(tools/'ground_capture.py'))
        capture=True
except Exception:
    log(traceback.format_exc())
finally:
    if not capture:
        u.SystemLibrary.execute_console_command(world,'QUIT_EDITOR')
