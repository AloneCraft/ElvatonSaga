"""第1章の環境音、足音通知、林床の風を既存の素材とレベルへ接続する。"""

from pathlib import Path

AUDIO='/Game/Evs/Audio/Chapter01'
WINDS=('/Game/Evs/Art/Ground/Grove/M_BeechFern_Ground_UpperGrove',
       '/Game/Evs/Art/Ground/Grove/M_EvsClover_UpperGrove')
TRACK='EvsChapter01Footsteps'
AMBIENCE=(
    ('Morning_MarketAmbience','SW_Chapter01Market',(-103560,-283340,2085),2400.,3000.,.26),
    ('Morning_RiverBreeze','SW_Chapter01Wind',(-92200,-299820,1910),2050.,4300.,.25),
    ('Morning_UpperBreeze','SW_Chapter01Wind',(-84000,-310500,2400),1750.,4250.,.22),
)


def load_sounds(u,wav_dir):
    lib=u.EditorAssetLibrary
    data={}
    falloff_path=AUDIO+'/SA_Chapter01Footsteps'
    if lib.does_asset_exist(falloff_path):
        falloff=u.load_asset(falloff_path)
    else:
        falloff=u.AssetToolsHelpers.get_asset_tools().create_asset('SA_Chapter01Footsteps',AUDIO,
                      u.SoundAttenuation,u.SoundAttenuationFactory())
        settings=falloff.get_editor_property('attenuation')
        settings.set_editor_property('attenuation_shape_extents',u.Vector(100,0,0))
        settings.set_editor_property('falloff_distance',670.)
        falloff.set_editor_property('attenuation',settings)
        assert lib.save_loaded_asset(falloff,False)
    for key in ('Wind','Market','StepL','StepR'):
        name='SW_Chapter01'+key
        asset=u.load_asset(AUDIO+'/'+name) if lib.does_asset_exist(AUDIO+'/'+name) else None
        if not asset:
            task=u.AssetImportTask()
            for prop,value in dict(filename=str(Path(wav_dir)/(name+'.wav')),destination_path=AUDIO,
                                   automated=True,save=False,replace_existing=False).items():
                task.set_editor_property(prop,value)
            u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
            asset,=task.get_objects()
        assert isinstance(asset,u.SoundWave)
        asset.set_editor_property('looping',not key.startswith('Step'))
        if key.startswith('Step'):
            asset.set_editor_property('attenuation_settings',falloff)
        assert lib.save_loaded_asset(asset,False)
        data[name]=asset
    return data


def ambience(u,actors,*,verify=False):
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    for label,name,location,radius,falloff,volume in AMBIENCE:
        matches=[actor for actor in actors if actor.get_actor_label()==label]
        path=AUDIO+'/'+name
        sound=u.load_asset(path)
        assert isinstance(sound,u.SoundWave) and sound.get_editor_property('looping')
        if matches or verify:
            actor,=matches
            component=actor.get_component_by_class(u.AudioComponent)
            assert component.get_editor_property('sound')==sound and (actor.get_actor_location()-u.Vector(*location)).length()<.1
            continue
        actor=api.spawn_actor_from_class(u.AmbientSound,u.Vector(*location))
        actor.set_actor_label(label)
        actor.set_folder_path('EVS/美術/第01章/環境音')
        actor.set_editor_property('tags',[u.Name('EvsChapterSound')])
        actor.set_actor_enable_collision(False)
        component=actor.get_component_by_class(u.AudioComponent)
        component.set_sound(sound)
        component.set_editor_property('auto_activate',True)
        component.set_volume_multiplier(volume)
        component.set_editor_property('override_attenuation',True)
        shape=component.get_editor_property('attenuation_overrides')
        shape.set_editor_property('attenuation_shape_extents',u.Vector(radius,0,0))
        shape.set_editor_property('falloff_distance',falloff)
        component.set_editor_property('attenuation_overrides',shape)


def wind(u,*,verify=False):
    ed=u.MaterialEditingLibrary
    prop=u.MaterialProperty.MP_WORLD_POSITION_OFFSET
    for i,path in enumerate(WINDS):
        mat=u.load_asset(path)
        existing=ed.get_material_property_input_node(mat,prop)
        name='Evs grounded grove breeze'
        if existing or verify:
            assert existing and isinstance(existing,u.MaterialExpressionCustom) and existing.get_editor_property('description')==name
            continue
        offset=ed.create_material_expression(mat,u.MaterialExpressionCustom,-230,2450)
        offset.set_editor_property('description',name)
        offset.set_editor_property('output_type',u.CustomMaterialOutputType.CMOT_FLOAT3)
        offset.set_editor_property('code',f"""
float h = saturate((Local.z - BoundsMin.z) / max(BoundsSize.z, 1.0));
float phase = dot(World.xy, float2(0.0038, 0.0021));
float gust = 0.63 + 0.29 * sin(Seconds * 1.6 + phase * 0.39);
float bend = (sin(Seconds * 3.3 + phase) + 0.22 * sin(Seconds * 7.2 - phase * 1.7));
return float3(0.88, 0.47, 0.037) * h*h * gust * bend * {2.85 if i==0 else 1.35};
""")
        pos=ed.create_material_expression(mat,u.MaterialExpressionWorldPosition,-830,2790)
        pos.set_editor_property('world_position_shader_offset',u.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
        local=ed.create_material_expression(mat,u.MaterialExpressionPreSkinnedPosition,-830,2480)
        bounds=ed.create_material_expression(mat,u.MaterialExpressionPreSkinnedLocalBounds,-835,2250)
        clock=ed.create_material_expression(mat,u.MaterialExpressionTime,-850,3000)
        links=(('Local',local,''),('BoundsMin',bounds,'Min'),('BoundsSize',bounds,'Extents'),('World',pos,''),('Seconds',clock,''))
        pins=[]
        for pin,_,_ in links:
            item=u.CustomInput()
            item.set_editor_property('input_name',pin)
            pins.append(item)
        offset.set_editor_property('inputs',pins)
        assert all(ed.connect_material_expressions(node,out,offset,pin) for pin,node,out in links)
        assert ed.connect_material_property(offset,'',prop)
        ed.recompile_material(mat)
        assert u.EditorAssetLibrary.save_loaded_asset(mat,False)


def footsteps(u,sounds):
    anim=u.AnimationLibrary
    lib=u.EditorAssetLibrary
    folder='/Game/Characters/Mannequins/Anims/Unarmed/Walk'
    result={}
    for path in sorted(lib.list_assets(folder,recursive=False,include_folder=False)):
        sequence=u.load_asset(path)
        if not isinstance(sequence,u.AnimSequence):
            continue
        if anim.is_valid_anim_notify_track_name(sequence,TRACK):
            raise RuntimeError('足音の通知トラックが既に存在します '+path)
        length=sequence.get_play_length()
        samples=[length*i/60 for i in range(60)]
        poses=[u.AnimPoseExtensions.get_anim_pose_at_time(sequence,t,u.AnimPoseEvaluationOptions())
               for t in samples]
        candidates=[]
        for side in ('l','r'):
            bone='foot_'+side
            heights=[u.AnimPoseExtensions.get_bone_pose(pose,bone,u.AnimPoseSpaces.WORLD).translation.z for pose in poses]
            # 接地して低くなった最初の候補を使い、周期の端で重複させない。
            lowest=min(heights)
            lift=max(heights)-lowest
            assert lift>4
            indexes=[i for i,h in enumerate(heights)
                     if h<=lowest+.19*lift and heights[(i-2)%60]>h]
            candidates.append([(i,side,lowest,lift,(heights[(i-3)%60]-heights[i])/(lift+.01))
                               for i in indexes])
        pairs=[(left,right) for left in candidates[0] for right in candidates[1] if 12<=abs(left[0]-right[0])<=48]
        left,right=max(pairs,key=lambda pair:sum(row[-1] for row in pair)-abs(abs(pair[0][0]-pair[1][0])-30)*.012)
        contact=[(max(.015,samples[index]),side,base,base+lift) for index,side,base,lift,_ in (left,right)]
        anim.add_animation_notify_track(sequence,TRACK)
        for time,side,_,_ in sorted(contact):
            notify=anim.add_animation_notify_event(sequence,TRACK,time,u.AnimNotify_PlaySound)
            notify.set_editor_property('sound',sounds['SW_Chapter01Step'+side.upper()])
            notify.set_editor_property('volume_multiplier',.38)
        assert lib.save_loaded_asset(sequence,False)
        result[path]=contact
    assert len(result)==8
    return result
