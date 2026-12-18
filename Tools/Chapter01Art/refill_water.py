"""既存の再通水アクターだけに、岸のなじみと波紋のある水面を割り当てる。"""

MATERIAL = '/Game/Evs/Art/Ground/M_EvsRiverRefill'
LABEL = 'EVS_RiverRefill_RIV-001642_refill'
RIPPLE = """float radius = length(offsetCm);
float front = age * 94.0;
float crest = sin((radius - front) * 0.36);
float falloff = 1.0 - smoothstep(6.0, 18.0, abs(radius - front));
float life = saturate(age * 14.0) * (1.0 - smoothstep(0.33, 0.82, age));
return offsetCm * rsqrt(max(radius*radius, 1.0)) * crest * falloff * life;
"""


def build_material(u):
    from ground_material import asset,save

    ed = u.MaterialEditingLibrary
    lib = u.EditorAssetLibrary
    if lib.does_asset_exist(MATERIAL):
        material = u.load_asset(MATERIAL)
        revision = lib.get_metadata_tag(material,'EvsRefillWater')
        if revision=='3':
            return material
        if revision not in ('1','2'):
            raise RuntimeError('再通水用と同名の材質があります')
        ed.delete_all_material_expressions(material)
    else:
        material = asset('M_EvsRiverRefill',u.Material,u.MaterialFactoryNew)
    material.set_editor_property('blend_mode',u.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('shading_model',u.MaterialShadingModel.MSM_UNLIT)

    def node(kind,x,y,**values):
        item = ed.create_material_expression(material,getattr(u,'MaterialExpression'+kind),x,y)
        for key,value in values.items():
            item.set_editor_property(key,value)
        return item

    def link(source,target,pin='',output=''):
        if not ed.connect_material_expressions(source,output,target,pin):
            raise RuntimeError((source.get_name(),target.get_name(),pin))
        return target

    def prop(source,key):
        if not ed.connect_material_property(source,'',getattr(u.MaterialProperty,'MP_'+key)):
            raise RuntimeError(key)

    def custom(code,output,connections,x,y):
        item = node('Custom',x,y,code=code,output_type=getattr(u.CustomMaterialOutputType,output))
        inputs = []
        for name in connections:
            pin = u.CustomInput()
            pin.set_editor_property('input_name',name)
            inputs.append(pin)
        item.set_editor_property('inputs',inputs)
        for name,(source,output_pin) in connections.items():
            link(source,item,name,output_pin)
        return item

    world = node('WorldPosition',-1300,435)
    time = node('Time',-1300,655)
    coords = node('TextureCoordinate',-1300,250)
    camera = node('CameraVectorWS',-1320,-260)
    fresnel = custom('return pow(saturate(1.0-abs(ViewDirection.z)), 2.9);','CMOT_FLOAT1',
                     {'ViewDirection':(camera,'')},-950,-150)
    edge = custom('float edge = min(UV.x, 1.0-UV.x); return smoothstep(0.0,0.155,edge);',
                  'CMOT_FLOAT1',{'UV':(coords,'')},-1040,250)
    strength = link(fresnel,node('Multiply',-695,-150,const_b=.25),'A')
    opacity = link(strength,node('Add',-450,-150,const_b=.62),'A')
    blend = link(opacity,node('Multiply',-210,50),'A')
    link(edge,blend,'B')
    fade = link(blend,node('DepthFade',60,50,fade_distance_default=48.),'Opacity')
    prop(fade,'OPACITY')
    impact = node('VectorParameter',-1290,850,parameter_name='FootImpact',
                  default_value=u.LinearColor(0.,0.,0.,-1000.))
    epoch = node('ScalarParameter',-1290,1040,parameter_name='FootImpactTime',default_value=-1000.)
    color = custom(
        'float2 p = Position.xy*0.01; '
        'float ripple = sin(4.1*p.x+6.2*p.y+Seconds*1.2)*sin(5.2*p.x-3.8*p.y+Seconds*0.83)*0.010; '
        'float3 tint = lerp(float3(0.065,0.090,0.083), float3(0.19,0.24,0.25), Grazing); '
        'tint += ripple * (0.25+Grazing); '
        'float age = Seconds-ImpactTime; if (age < 0.0 || age >= 0.82) return tint; '
        'float2 offsetCm = Position.xy-Impact.xy; '
        + RIPPLE.replace('return offsetCm', 'float2 contact = offsetCm') +
        'return max(tint + 0.12*dot(contact, float2(-0.41,0.91)), 0.0);',
        'CMOT_FLOAT3',{'Position':(world,''),'Seconds':(time,''),'Impact':(impact,'RGB'),
                        'ImpactTime':(epoch,''),'Grazing':(fresnel,'')},-690,640)
    prop(color,'EMISSIVE_COLOR')
    lib.set_metadata_tag(material,'EvsRefillWater','3')
    ed.recompile_material(material)
    save(material)
    return material


def apply(u,actors,log,*,verify=False):
    actor, = [item for item in actors if item.get_actor_label()==LABEL]
    comp, = actor.get_components_by_class(u.DynamicMeshComponent)
    if actor.get_actor_enable_collision() or comp.get_collision_enabled()!=u.CollisionEnabled.NO_COLLISION:
        raise RuntimeError('再通水面の当たり設定が異なります')
    current = comp.get_material(0)
    target = current and current.get_path_name().split('.')[0]==MATERIAL
    if verify or target:
        if not target:
            raise RuntimeError('再通水面の材質がありません')
        log('再通水面を照合',comp.get_dynamic_mesh().get_triangle_count())
        return comp.get_dynamic_mesh().get_triangle_count()
    if not current or current.get_base_material().get_name()!='M_EvsWater':
        raise RuntimeError('既存の再通水面の材質が更新されています')
    mesh = comp.get_dynamic_mesh()
    count = mesh.get_triangle_count()
    if count<=0 or count%2:
        raise RuntimeError('再通水面の三角形の並びが異なります')
    material = build_material(u)
    uv = u.GeometryScript_UVs
    uv.set_num_uv_sets(mesh,1)
    positions = u.GeometryScript_MeshQueries
    for i in range(0,count,2):
        first = positions.get_triangle_positions(mesh,i)
        second = positions.get_triangle_positions(mesh,i+1)
        if not first[0] or not second[0] or first[2]!=second[2] or first[3]!=second[1]:
            raise RuntimeError('再通水面の帯の頂点順が異なります')
        t0,t1 = i/count,(i+2)/count
        for triangle,points in ((i,((0.,t0),(0.,t1),(1.,t0))),
                                (i+1,((1.,t0),(0.,t1),(1.,t1)))):
            coords = u.GeometryScriptUVTriangle(*(u.Vector2D(*point) for point in points))
            _,valid = uv.set_mesh_triangle_u_vs(mesh,0,triangle,coords,True)
            if not valid:
                raise RuntimeError('再通水面のUVを書けません')
    comp.set_material(0,material)
    log('再通水面の材質を更新',count)
    return count
