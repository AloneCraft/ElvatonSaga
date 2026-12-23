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
    from ground_area_editor import terrain_slopes
    data = terrain_slopes(u, world, geo)
    if not any(value < 35 for value in data):
        raise RuntimeError('地形法線を取得できません')
    return data


def village_groundcover(actors, state, excluded, profile, *, verify=False):
    from pcg_groundcover import update_settlement
    update_settlement(u,world,actors,state,excluded,profile,log,verify=verify)


def chapter_tiles(actors,mat,update=False,close_detail=False):
    """章の外や他の担当が作った材質には触れない。"""
    old=u.load_asset('/Game/Evs/Art/Morning/M_Chapter_Banks')
    if not old or not mat:
        raise RuntimeError('地表材質がありません')
    variant_path=''
    if close_detail:
        package,name=mat.get_path_name().rsplit('.',1)
        variant_path=f'{package}Close.{name}Close'
    tiles=[]
    for actor in actors:
        if not isinstance(actor,u.LandscapeProxy):
            continue
        for c in actor.get_components_by_class(u.LandscapeComponent):
            r,h,_=u.SystemLibrary.get_component_bounds(c)
            if r.x+h.x<-150000 or r.x-h.x>-34000 or r.y+h.y<-363000 or r.y-h.y>-233000:
                continue
            prev=c.get_editor_property('override_material')
            variant=variant_path and prev and prev.get_path_name()==variant_path
            if prev!=mat and not variant and (not update or prev!=old):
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
    from paint_masks import PaintState,plant_baseline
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
        plants=plant_baseline(state,saved)
        if '-evsexportpaint' in u.SystemLibrary.get_command_line().lower().split():
            if small or set(LAYERS)!=set(state.applied) or not set(LAYERS)<=set(map(str,land.get_target_layer_names())):
                raise RuntimeError('対象の塗装を確認できません')
            from forest_litter_detail import require_unedited, saved_actor
            require_unedited(u, saved_actor(actors))
            from barrier_outcrops import owner as barrier_art
            barrier_art(u,actors)
            from upper_grove import active as active_groves
            groves=active_groves(u,actors,saved)
            import river_stone_bars as stone_bars
            has_stone_bars=bool(stone_bars.owner(u,actors)) or saved.get('river_stone_bars',False)
            import town_fields
            has_fields=bool(town_fields.owned_actors(actors)) or saved.get('village_fields',False)
            if has_fields:
                town_fields.verify(u,actors)
            from pcg_groundcover import chapter_patches,chapter_reservations,saved_actors as pcg_actors,update as pcg_floor
            has_pcg_floor=bool(pcg_actors(u,actors))
            has_pcg_meadow=bool(pcg_actors(u,actors,patch=True)) or saved.get('pcg_meadow',False)
            from ground_checkpoint import checkpoint
            registry=tools/'Registration'
            saved_geo,saved_rect,_,saved_excluded=chapter(lab,registry,[])
            if saved_geo!=state.geometry or tuple(saved_rect)!=tuple(saved['rect']):
                raise RuntimeError('地図と塗装の範囲が変化しています')
            import river_margin
            has_margin=bool(river_margin.owner(actors)) or saved.get('river_margin',False)
            if has_margin:
                river_margin.verify(u,actors,state.geometry,state.applied,river_margin.mask(saved_excluded,state.manual),
                                    with_driftwood=saved.get('river_driftwood',False),
                                    debris_profile=saved.get('river_debris_profile'))
            if has_pcg_floor or saved.get('pcg_groundcover'):
                pcg_floor(u,world,actors,saved_geo,state.applied,saved_excluded,chapter_reservations(registry),log,verify=True)
            if has_pcg_meadow:
                pcg_floor(u,world,actors,saved_geo,state.applied,saved_excluded,(),log,verify=True,patches=chapter_patches())
            if saved.get('settlement_groundcover') is not None:
                village_groundcover(actors,state,saved_excluded,saved['settlement_groundcover'],verify=True)
            if has_stone_bars:
                stone_bars.update(u,world,actors,saved_geo,state.applied,saved_excluded,log,verify=True)
            forest=saved.get('forest')
            if forest is not None:
                from forest_floor import checkpoint as forest_checkpoint
                forest=forest_checkpoint(u,actors,forest)
                log('林床の削除・手配置を退避',len(forest['removed']),len(forest['manual']))
            else:
                from forest_floor import LABELS,require_history
                require_history(u,[a for a in actors if a.get_actor_label() in LABELS])
            capture_reaches=None
            if saved.get('river_reaches'):
                from river_reach import synchronize
                sketch=read(lab/'WorldData/W1/sketch.json')

                def capture_reaches(edited):
                    return synchronize(u,world,sketch,saved['river_reaches'],edited,saved_excluded,
                                       previous=state,export_only=True)
            exported=checkpoint(editor,saved_rect,state,lab/'paint-export.json',forest,saved.get('brush_exclude'),
                                saved.get('brush_cells'),plants=plants,
                                pcg_groundcover=has_pcg_floor or saved.get('pcg_groundcover',False),
                                pcg_meadow=has_pcg_meadow,river_stone_bars=has_stone_bars,
                                village_fields=has_fields,river_margin=has_margin,
                                river_driftwood=saved.get('river_driftwood',False),
                                river_debris_profile=saved.get('river_debris_profile'),
                                settlement_meadow=saved.get('settlement_meadow'),
                                settlement_groundcover=saved.get('settlement_groundcover'),
                                capture_reaches=capture_reaches,**groves)
            log('手編集を書き出し',sum(exported.manual))
            return
        if measure(editor,saved['rect'],LAYERS)!=state.applied:
            raise RuntimeError('再読込後の重みが不一致')
        if saved.get('village_fields') or '-evsvillagefields' in cmd:
            from town_fields import verify as verify_fields
            verify_fields(u,actors)
            log('畑と水田を照合')
        if saved.get('river_margin') or '-evsrivermargin' in cmd or '-evsriverdriftwood' in cmd:
            import river_margin
            geometry,_,_,exclusions=chapter(lab,tools/'Registration',[])
            if geometry!=state.geometry:
                raise RuntimeError('川岸の範囲が塗装の記録と一致しません')
            counts=river_margin.verify(u,actors,geometry,state.applied,river_margin.mask(exclusions,state.manual),
                                       with_driftwood=saved.get('river_driftwood',False) or '-evsriverdriftwood' in cmd,
                                       debris_profile=saved.get('river_debris_profile'))
            log('川岸の小物を照合',sum(counts.values()),dict(counts))
        if saved.get('river_reaches'):
            from river_reach import synchronize
            geometry,_,_,exclusions=chapter(lab,tools/'Registration',[])
            if geometry!=state.geometry:
                raise RuntimeError('川の区間と塗装の範囲が一致しません')
            sketch=read(lab/'WorldData/W1/sketch.json')
            synchronize(u,world,sketch,saved['river_reaches'],state,exclusions,verify_only=True)
            log('川の区間を照合',len(saved['river_reaches']))
        if not set(LAYERS)<=set(map(str,land.get_target_layer_names())):
            raise RuntimeError('登録が保存されていません')
        if small:
            log('再読込一致',land.get_editor_property('landscape_material').get_path_name())
        else:
            if '-evsridgefinal' in u.SystemLibrary.get_command_line().lower().split():
                from ridge_tiles import fill
                fill(u,actors,log,verify=True,ridge=True)
            else:
                chapter_tiles(actors,u.load_asset('/Game/Evs/Art/Ground/M_EvsGround'),
                              close_detail='-evsgroundclosedetail' in u.SystemLibrary.get_command_line().lower().split())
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
                from river_exposure import verify as verify_exposure
                verify_edge(u,actors,state.geometry,state.applied,log,expect_graded='-evsgradededge' in flags,plants=plants)
                verify_exposure(u,actors,log)
            if '-evsbeechbank' in flags:
                from ground_colony import verify_beech
                verify_beech(u,actors,log)
            from upper_grove import GROVES,active,barrier_lines,protected,update as grove_update
            for key,enabled in active(u,actors,saved).items():
                if not enabled and '-evs'+key.replace('_','') not in flags:
                    continue
                grove_geo,grove_rect,_,grove_excluded=chapter(lab,tools/'Registration',[])
                if grove_geo!=state.geometry or tuple(grove_rect)!=tuple(saved['rect']):
                    raise RuntimeError('上流の木立と地表の範囲が一致しません')
                spec=GROVES[key]
                grove_update(u,world,actors,grove_geo,state.applied,protected(grove_excluded,state,spec),
                             barrier_lines(lab),log,verify=True,grove=spec)
            if '-evsriverstonebars' in flags or saved.get('river_stone_bars'):
                import river_stone_bars as stone_bars
                stone_excluded=stone_bars.exclusion(lab,tools/'Registration',state.geometry)
                stone_bars.update(u,world,actors,state.geometry,state.applied,stone_excluded,log,verify=True)
            if '-evsoutcropgroup' in flags:
                from bank_stone import verify as verify_outcrop
                verify_outcrop(u,actors,tools/'Registration',log)
            if '-evsbarriervariety' in flags:
                from barrier_outcrops import verify as verify_barrier
                verify_barrier(u,actors,tools/'Registration',log)
            if '-evsriverlogseat' in flags:
                from river_log_seat import align as align_logs
                align_logs(u,world,actors,lab,tools/'Registration',log,verify=True)
            if '-evsforestfloor' in flags:
                from forest_floor import verify as verify_forest
                verify_forest(u,actors,state.geometry,plants,log,saved.get('forest'))
            if '-evsforestlitterdetail' in flags:
                from forest_litter_detail import verify as verify_litter_detail
                verify_litter_detail(u,actors,state.geometry,state.applied,log)
            verify_floor='-evspcggroundcover' in flags or saved.get('pcg_groundcover')
            verify_meadow='-evspcgmeadow' in flags or saved.get('pcg_meadow')
            if verify_floor or verify_meadow:
                from pcg_groundcover import chapter_patches,chapter_reservations,update as pcg_floor
                registry=tools/'Registration'
                geo,rect,_,excluded=chapter(lab,registry,[])
                if geo!=state.geometry or list(rect)!=saved['rect']:
                    raise RuntimeError('PCG林床と塗装の範囲が一致しません')
                if verify_floor:
                    pcg_floor(u,world,actors,geo,state.applied,excluded,chapter_reservations(registry),log,verify=True)
                if verify_meadow:
                    pcg_floor(u,world,actors,geo,state.applied,excluded,(),log,verify=True,patches=chapter_patches())
            if saved.get('settlement_groundcover') is not None:
                registry=tools/'Registration'
                geo,rect,_,excluded=chapter(lab,registry,[])
                if geo!=state.geometry or list(rect)!=saved['rect']:
                    raise RuntimeError('村の補助配置と塗装の範囲が一致しません')
                village_groundcover(actors,state,excluded,saved['settlement_groundcover'],verify=True)
            if '-evsgroundclosedetail' in flags:
                from ground_close_detail import assign as close_detail
                close_detail(u,actors,log,verify=True)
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
    slope=None
    if not small:
        slope=slopes(geo)
        geo,rect,generated,excluded=chapter(lab,tools/'Registration',trees,bounds,slope)
    log('地形',geo,rect,'木',len(trees),'重み',[(k,len(v)-v.count(0)) for k,v in generated.items()])
    if not all(any(generated[k]) for k in ('ForestFloor','Riverbed')):
        raise RuntimeError('試験範囲に森と川が必要です')
    for name in LAYERS:
        editor.register(name)
    log('登録',land.get_target_layer_names())
    before=measure(editor,rect,LAYERS)
    history={}
    saved={}
    previous=None
    previous_excluded=None
    if stage in ('refresh','rebuild'):
        saved=read(state_path)
        if tuple(saved['rect'])!=tuple(rect):
            raise RuntimeError('手修正の記録と現在の範囲が異なります')
        previous=PaintState.restore(saved['data'])
        if 'brush_exclude' in saved:
            from paint_masks import unpack
            previous_excluded=unpack(saved['brush_exclude'])
        if 'forest' in saved:
            if '-evsforestfloor' not in cmd:raise RuntimeError('林床の記録があるため -EvsForestFloor が必要です')
            history['forest']=saved['forest']
    elif not small and state_path.exists():
        raise RuntimeError('初回の記録があります。更新か復元を指定してください')
    if not small:
        import town_fields
        if profile := saved.get('settlement_meadow'):
            from surface import settlement_meadow
            town=read(lab/'WorldData/W1/towns/TWN-000801.json')
            original=generated['Meadow']
            cover=settlement_meadow(geo,generated,excluded,town,profile)
            generated['Meadow']=bytes(old if angle>34 else new for old,new,angle in zip(original,cover,slope))
            history['settlement_meadow']=profile
        existing_fields=town_fields.owned_actors(actors)
        has_fields=bool(existing_fields) or '-evsvillagefields' in cmd or (
            stage in ('refresh','rebuild') and saved.get('village_fields',False))
        if has_fields:
            if existing_fields:
                town_fields.verify(u,actors)
            elif stage=='refresh' and saved.get('village_fields'):
                raise RuntimeError('保存済みの畑か水田が削除されています')
            generated=town_fields.suppress_meadow(geo,generated,excluded)
            history['village_fields']=True
    state,conflicts=plan(geo,before,generated,excluded,previous,stage=='rebuild',previous_excluded=previous_excluded)
    if conflicts:
        raise RuntimeError(conflicts)
    if not small and generated!=state.applied:
        from paint_masks import pack
        history['plant_baseline']={key:pack(values) for key,values in generated.items()}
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
    if not small and has_fields and not existing_fields:
        plots=town_fields.build(u,world,actors,geo,state.applied,excluded)
        log('畑と水田を配置',plots)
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
    if stage in ('refresh','rebuild','chapter') and '-evsfallledges' in u.SystemLibrary.get_command_line().lower().split():
        from ground_crags import apply as crags
        crags(u,world,actors,lab,log,fall=True)
        actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
    if stage in ('refresh','rebuild','chapter') and '-evscolony' in u.SystemLibrary.get_command_line().lower():
        from ground_colony import place
        place(u,lab,world,actors,geo,state.applied,tools/'Registration',log,plants=generated)
    if stage in ('refresh','rebuild','chapter') and '-evsriveredge' in u.SystemLibrary.get_command_line().lower().split():
        from river_edge import place as place_edge
        from river_exposure import place as place_exposure
        actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
        place_edge(u,world,actors,geo,state.applied,log,persist=True,plants=generated)
        place_exposure(u,actors,log)
        actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
    if stage in ('refresh','rebuild','chapter') and '-evsforestfloor' in u.SystemLibrary.get_command_line().lower().split():
        from forest_floor import install as plant_forest,verify as verify_forest
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        track='-evsforestedits' in cmd or 'forest' in history
        plant_forest(u,world,api.get_all_level_actors(),geo,generated,log,persist=True,history=history if track else None)
        actors=api.get_all_level_actors()
        verify_forest(u,actors,geo,generated,log,history.get('forest'))
    if stage in ('refresh','rebuild','chapter') and '-evsforestlitterdetail' in cmd:
        from forest_litter_detail import install as plant_litter_detail
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        plant_litter_detail(u,world,api.get_all_level_actors(),geo,state.applied,log)
        actors=api.get_all_level_actors()
    restore_pcg_floor = stage in ('refresh','rebuild') and saved.get('pcg_groundcover')
    if stage in ('refresh','rebuild','chapter') and ('-evspcggroundcover' in cmd or restore_pcg_floor):
        from pcg_groundcover import chapter_reservations,update as pcg_floor
        registry=tools/'Registration'
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        pcg_floor(u,world,api.get_all_level_actors(),geo,state.applied,excluded,chapter_reservations(registry),log)
        actors=api.get_all_level_actors()
        history['pcg_groundcover']=True
    if stage in ('refresh','rebuild','chapter'):
        from pcg_groundcover import chapter_patches,saved_actors as pcg_actors,update as pcg_floor
        restore_meadow=stage in ('refresh','rebuild') and saved.get('pcg_meadow')
        if '-evspcgmeadow' in cmd or restore_meadow or pcg_actors(u,actors,patch=True):
            pcg_floor(u,world,actors,geo,state.applied,excluded,(),log,patches=chapter_patches())
            actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
            history['pcg_meadow']=True
        if saved.get('settlement_groundcover') is not None:
            village_groundcover(actors,state,excluded,saved['settlement_groundcover'])
            actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
            history['settlement_groundcover']=saved['settlement_groundcover']
    if stage in ('refresh','chapter','rebuild') and '-evswood' in u.SystemLibrary.get_command_line().lower():
        from ground_wood import apply
        apply(u,actors,log,reuse_existing='-evsreusewood' in cmd)
    if stage in ('refresh','rebuild','chapter') and '-evsoutcrops' in u.SystemLibrary.get_command_line().lower().split():
        from ground_seat import outcrops
        outcrops(u,actors,tools/'Registration',log)
    if stage in ('refresh','rebuild','chapter') and '-evsoutcropgroup' in u.SystemLibrary.get_command_line().lower().split():
        import bank_stone
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        bank_stone.preview(u,world,api.get_all_level_actors(),tools/'Registration',log,False,grouped=True,persist=True)
        actors=api.get_all_level_actors()
        bank_stone.verify(u,actors,tools/'Registration',log)
    if stage in ('refresh','rebuild','chapter') and '-evsbarriervariety' in cmd:
        from barrier_outcrops import install as barrier_art
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        barrier_art(u,world,api.get_all_level_actors(),tools/'Registration',log)
        actors=api.get_all_level_actors()
    if stage in ('refresh','rebuild','chapter') and '-evsriverlogseat' in cmd:
        from river_log_seat import align as align_logs
        align_logs(u,world,actors,lab,tools/'Registration',log)
    if stage in ('refresh','rebuild','chapter'):
        from upper_grove import GROVES,active,barrier_lines,protected,update as grove_update
        for key,enabled in active(u,actors,saved).items():
            if not enabled and '-evs'+key.replace('_','') not in cmd:
                continue
            _,_,_,grove_excluded=chapter(lab,tools/'Registration',[])
            spec=GROVES[key]
            grove_update(u,world,actors,geo,state.applied,protected(grove_excluded,state,spec),
                         barrier_lines(lab),log,grove=spec)
            actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
            history[key]=True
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
    if stage in ('refresh','rebuild','chapter') and '-evsgroundclosedetail' in cmd:
        from ground_close_detail import assign as close_detail
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        close_detail(u,api.get_all_level_actors(),log,create=True)
    if stage in ('refresh','rebuild','chapter') and '-evsbakeshinglegrass' in cmd:
        from shingle_bands import apply_to_map as shingle_bands
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        shingle_bands(u,api.get_all_level_actors(),lab,log)
    if stage in ('refresh','rebuild','chapter') and '-evscastleapproach' in cmd:
        from castle_approach import build as castle_approach
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        castle_approach(u,world,api.get_all_level_actors(),tools/'Registration',log)
    if stage in ('refresh','rebuild','chapter') and '-evstownfoundations' in cmd:
        from town_foundations import build as town_foundations
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        town_foundations(u,world,api.get_all_level_actors(),log)
    if stage in ('refresh','rebuild','chapter') and '-evsferrymud' in cmd:
        from ferry_mud import build as ferry_mud
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        ferry_mud(u,world,api.get_all_level_actors(),log)
    if stage in ('refresh','rebuild','chapter') and '-evschapteraudio' in cmd:
        from chapter_sound import ambience,wind
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        ambience(u,api.get_all_level_actors())
        wind(u,verify=True)
    if stage in ('refresh','rebuild','chapter') and '-evsriverpuddles' in cmd:
        from river_puddles import build as river_puddles
        _,_,_,puddle_excluded=chapter(lab,tools/'Registration',[])
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        river_puddles(u,world,api.get_all_level_actors(),state.geometry,state.applied,puddle_excluded,log)
    if stage in ('refresh','rebuild','chapter') and '-evsrefillwater' in cmd:
        from refill_water import apply as refill_water
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        refill_water(u,api.get_all_level_actors(),log)
    if stage in ('refresh','rebuild','chapter'):
        import river_stone_bars as stone_bars
        current=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
        if '-evsriverstonebars' in cmd or saved.get('river_stone_bars') or stone_bars.owner(u,current):
            stone_excluded=stone_bars.exclusion(lab,tools/'Registration',state.geometry)
            stone_bars.update(u,world,current,state.geometry,state.applied,stone_excluded,log)
            history['river_stone_bars']=True
        import river_margin
        has_margin=bool(river_margin.owner(current))
        profile=saved.get('river_debris_profile')
        if '-evsuseriverdebrisblueprint' in cmd:
            from river_debris_blueprint import WOODLAND,debris_profile
            profile=debris_profile(u,WOODLAND)
        with_driftwood=saved.get('river_driftwood',False) or '-evsriverdriftwood' in cmd or profile is not None
        if '-evsrivermargin' in cmd or has_margin or saved.get('river_margin') or with_driftwood:
            counts=river_margin.install(u,world,current,geo,state.applied,river_margin.mask(excluded,state.manual),
                                         replace=has_margin and stage=='refresh',with_driftwood=with_driftwood,
                                         debris_profile=profile)
            history['river_margin']=True
            if with_driftwood:
                history['river_driftwood']=True
            if profile is not None:
                history['river_debris_profile']=profile
            log('川岸の小物を配置',sum(counts.values()),dict(counts))
        if saved.get('river_reaches'):
            from river_reach import synchronize
            sketch=read(lab/'WorldData/W1/sketch.json')
            history['river_reaches']=synchronize(u,world,sketch,saved['river_reaches'],state,excluded,
                                                previous=previous if stage=='refresh' else None,
                                                previous_excluded=previous_excluded)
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
        if '-evsmarketpavingedge' in cmd:
            from market_paving_edge import build_edge
            dimensions,roads=build_edge(u,lab/'Work/Scratch/MarketPavingEdge')
            log('街路の外周を再生成',len(roads),dimensions)
    run()
    if stage=='verify' and '-evsmarketpavingedge' in cmd:
        from market_paving_edge import verify_edge
        dimensions,roads=verify_edge(u)
        log('街路の外周を再照合',len(roads),dimensions)
    if stage=='verify' and '-evsbakeshinglegrass' in cmd:
        from shingle_bands import apply_to_map as shingle_bands
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        shingle_bands(u,api.get_all_level_actors(),lab,log,verify=True)
    if stage=='verify' and '-evscastleapproach' in cmd:
        from castle_approach import build as castle_approach
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        castle_approach(u,world,api.get_all_level_actors(),tools/'Registration',log,verify=True)
    if stage=='verify' and '-evstownfoundations' in cmd:
        from town_foundations import build as town_foundations
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        town_foundations(u,world,api.get_all_level_actors(),log,verify=True)
    if stage=='verify' and '-evsferrymud' in cmd:
        from ferry_mud import build as ferry_mud
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        ferry_mud(u,world,api.get_all_level_actors(),log,verify=True)
    if stage=='verify' and '-evschapteraudio' in cmd:
        from chapter_sound import ambience,wind
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        ambience(u,api.get_all_level_actors(),verify=True)
        wind(u,verify=True)
    if stage=='verify' and '-evsriverpuddles' in cmd:
        from river_puddles import verify as verify_puddles
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        verify_puddles(u,api.get_all_level_actors(),log)
    if stage=='verify' and '-evsrefillwater' in cmd:
        from refill_water import apply as refill_water
        api=u.get_editor_subsystem(u.EditorActorSubsystem)
        refill_water(u,api.get_all_level_actors(),log,verify=True)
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
