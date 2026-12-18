"""市場の開始シーケンスに置く朝露と草の実寸の接写用素材。"""

from math import sin, pi

FOLDER = '/Game/Evs/Art/Ground/Sequences/MorningDew'


def material(u, name, code, *, water=False):
    lib = u.EditorAssetLibrary
    path = f'{FOLDER}/{name}'
    if lib.does_asset_exist(path):
        return u.load_asset(path)
    ed = u.MaterialEditingLibrary
    asset = u.AssetToolsHelpers.get_asset_tools().create_asset(
        name, FOLDER, u.Material, u.MaterialFactoryNew())
    shader = ed.create_material_expression(asset, u.MaterialExpressionCustom, 0, 0)
    shader.set_editor_property('code', code)
    shader.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT3)
    pin = u.CustomInput()
    pin.set_editor_property('input_name', 'Normal' if water else 'UV')
    shader.set_editor_property('inputs', [pin])
    expression = u.MaterialExpressionPixelNormalWS if water else u.MaterialExpressionTextureCoordinate
    source = ed.create_material_expression(asset, expression, -350, 0)
    assert ed.connect_material_expressions(source, '', shader, 'Normal' if water else 'UV')
    if water:
        asset.set_editor_property('blend_mode', u.BlendMode.BLEND_TRANSLUCENT)
        asset.set_editor_property('shading_model', u.MaterialShadingModel.MSM_UNLIT)
        edge = ed.create_material_expression(asset, u.MaterialExpressionFresnel, -350, 180)
        edge.set_editor_property('base_reflect_fraction', .12)
        assert ed.connect_material_property(edge, '', u.MaterialProperty.MP_OPACITY)
        assert ed.connect_material_property(shader, '', u.MaterialProperty.MP_EMISSIVE_COLOR)
    else:
        asset.set_editor_property('two_sided', True)
        asset.set_editor_property('shading_model', u.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
        assert ed.connect_material_property(shader, '', u.MaterialProperty.MP_BASE_COLOR)
        assert ed.connect_material_property(shader, '', u.MaterialProperty.MP_SUBSURFACE_COLOR)
        rough = ed.create_material_expression(asset, u.MaterialExpressionConstant, -350, 180)
        rough.set_editor_property('r', .47)
        assert ed.connect_material_property(rough, '', u.MaterialProperty.MP_ROUGHNESS)
    ed.recompile_material(asset)
    assert lib.save_loaded_asset(asset, False)
    return asset


def blade_mesh(u):
    path = f'{FOLDER}/SM_EvsDewGrass'
    if u.EditorAssetLibrary.does_asset_exist(path):
        return u.load_asset(path)
    # 曲がった葉を並べ、先端を原点に置いた中央の葉に露を付ける。
    blades = (
        ((-12, 4, -24), (-14, -1, -3), (0, 0, 0), 1.6),
        ((-11, 5, -24), (-9, 6, 3), (-6, 8, 10), 1.0),
        ((-12, 4, -24), (-23, 4, -5), (-28, 3, 1), 1.3),
        ((-11, 3, -24), (-16, 0, -7), (-16, -2, 9), .8),
        ((-11, 4, -24), (1, 8, -9), (12, 11, -6), 1.1),
    )
    verts, uvs, triangles = [], [], []
    rows = 19
    for base, mid, tip, width in blades:
        base, mid, tip = (u.Vector(*point) for point in (base, mid, tip))
        at = len(verts)
        for i in range(rows):
            t = i/(rows-1)
            center = base*((1-t)**2)+mid*(2*t*(1-t))+tip*(t*t)
            spread = width*(.02+.98*sin(pi*(.11+.89*t))**.7)
            for across in (-1, 0, 1):
                verts.append(center+u.Vector(0, spread*across, -.30*abs(across)*spread))
                uvs.append(u.Vector2D((across+1)/2, t))
            if i:
                for col in range(2):
                    a = at+(i-1)*3+col
                    triangles.extend((u.IntVector(a,a+3,a+1),u.IntVector(a+1,a+3,a+4)))
    mesh = u.DynamicMesh()
    buffers = u.GeometryScriptSimpleMeshBuffers()
    for key,value in (('vertices',verts),('uv0',uvs),('triangles',triangles)):
        buffers.set_editor_property(key,value)
    u.GeometryScript_MeshEdits.append_buffers_to_mesh(mesh, buffers)
    assert mesh.get_triangle_count()==360
    options = u.GeometryScriptCreateNewStaticMeshAssetOptions()
    options.set_editor_property('enable_recompute_normals',True)
    asset, _ = u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(mesh,path,options)
    assert asset and u.EditorAssetLibrary.save_loaded_asset(asset, False)
    return asset


def dress(u, actors, sequence, start, end, keys, target):
    grass = material(u, 'M_EvsDewGrass',
        'float v=UV.y; float veins=0.81+0.19*sin(UV.x*62+v*5); '
        'float vein=1.0-smoothstep(0.015,0.075,abs(UV.x-.5)); '
        'return lerp(float3(.026,.060,.012),float3(.12,.24,.035),v)*veins'
        ' + vein*float3(.038,.042,.009);')
    drop = material(u, 'M_EvsDewDrop',
        'float glint=pow(saturate(dot(normalize(Normal),normalize(float3(-.54,-.3,.78)))),42); '
        'float sky=smoothstep(-.2,.75,Normal.z); '
        'return lerp(float3(.025,.051,.033),float3(.25,.31,.32),sky)+3.4*glint;',
        water=True)
    blade = blade_mesh(u)
    sphere = u.load_asset('/Engine/BasicShapes/Sphere')
    yaw = keys[0][1][5] + 90

    def prop(name, mesh, mat, events):
        first = events[0][1]
        actor = actors.spawn_actor_from_class(u.StaticMeshActor,u.Vector(*first[:3]),
                                               u.Rotator(*first[3:6]),transient=True)
        try:
            comp = actor.get_component_by_class(u.StaticMeshComponent)
            comp.set_mobility(u.ComponentMobility.MOVABLE)
            comp.set_collision_profile_name('NoCollision')
            comp.set_cast_shadow(False)
            comp.set_static_mesh(mesh)
            comp.set_material(0,mat)
            actor.set_actor_enable_collision(False)
            actor.set_actor_scale3d(u.Vector(*first[6:]))
            binding = sequence.add_spawnable_from_instance(actor)
            binding.set_display_name(name)
            spawn, = [track for track in binding.get_tracks() if isinstance(track,u.MovieSceneSpawnTrack)]
            section, = spawn.get_sections()
            section.set_range(start,end)
            track = binding.add_track(u.MovieScene3DTransformTrack).add_section()
            track.set_range(start,end)
            channels = track.get_channels_by_type(u.MovieSceneScriptingDoubleChannel)
            for frame,values in events:
                for channel,value in zip(channels,values):
                    channel.add_key(u.FrameNumber(start+frame),value)
        finally:
            actors.destroy_actor(actor)

    x,y,z = target
    prop('露を受ける葉',blade,grass,[(0,(x,y,z,0.,0.,yaw,1.,1.,1.))])
    frames = [(0,-.23,.0040,.0049),(21,-.25,.0050,.0058),(30,-.39,.0048,.0074),
              (34,-.60,.0046,.0057),(36,-1.31,.0046,.0054),(39,-4.26,.0046,.0054),
              (42,-9.73,.0046,.0054),(46,-20.80,.0036,.0041),(47,-23.5,.0001,.0001)]
    prop('葉先から落ちる朝露',sphere,drop,
         [(t,(x,y,z+dz,0.,0.,0.,r,r,h)) for t,dz,r,h in frames])
