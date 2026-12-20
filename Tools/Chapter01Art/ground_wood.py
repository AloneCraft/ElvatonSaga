"""検証コピーで板材と編み材を差し替える。元のQuixel材質には書き込まない。"""
def apply(u,actors,log,*,reuse_existing=False):
    from ground_material import DEST,ED,asset,save,sediment
    palette={'Oak':(.78,.76,.68),'Cedar':(.98,.94,.85),'Pitch':(.41,.38,.36),
             'Straw':(1.16,1.14,1.09),'Reed':(.70,.68,.63)}
    palette.update(HullOak=(.49,.54,.56),HullCedar=(.63,.68,.65),HullPitch=(.29,.32,.33))
    mats={}
    textures=None
    for name,color in palette.items():
        if reuse_existing:
            mat=u.load_asset(DEST+'M_EvsWeathered'+name)
            properties=(u.MaterialProperty.MP_BASE_COLOR,u.MaterialProperty.MP_NORMAL,u.MaterialProperty.MP_ROUGHNESS)
            if not isinstance(mat,u.Material) or not all(ED.get_material_property_input_node(mat,p) for p in properties):
                raise RuntimeError('舟・荷車の保存済み材質がありません '+name)
            mats[name]=mat
            continue
        if textures is None:
            textures=sediment(('Plank','Wicker'))
        basket=name in ('Straw','Reed')
        family='Wicker' if basket else 'Plank'
        mat=asset('M_EvsWeathered'+name,u.Material,u.MaterialFactoryNew)
        ED.delete_all_material_expressions(mat)
        def node(kind,x,y,**params):
            obj=ED.create_material_expression(mat,getattr(u,'MaterialExpression'+kind),x,y)
            for k,v in params.items():obj.set_editor_property(k,v)
            return obj
        def link(src,dst,pin):
            if not ED.connect_material_expressions(src,'',dst,pin):raise RuntimeError(pin)
            return dst
        def out(n,prop):
            if not ED.connect_material_property(n,'',getattr(u.MaterialProperty,'MP_'+prop)):raise RuntimeError(prop)
        texcoord=node('TextureCoordinate',-1600,0,u_tiling=6.25 if basket else 1.,v_tiling=6.25 if basket else 2.)
        uv=link(texcoord,node('Add',-1290,0),'A')
        ordinal=list(palette).index(name.removeprefix('Hull'))
        link(node('Constant2Vector',-1590,220,r=.317*ordinal,g=.273*ordinal),uv,'B')
        albedo=link(uv,node('TextureSample',-1030,0,texture=textures['T_Evs'+family+'_A'],sampler_type=u.MaterialSamplerType.SAMPLERTYPE_COLOR),'UVs')
        normal=link(uv,node('TextureSample',-1030,360,texture=textures['T_Evs'+family+'_N'],sampler_type=u.MaterialSamplerType.SAMPLERTYPE_NORMAL),'UVs')
        tint=node('Constant3Vector',-935,-220,constant=u.LinearColor(*color,1))
        colored=link(albedo,node('Multiply',-650,-70),'A')
        link(tint,colored,'B')
        rough=node('Constant',-350,320,r=.82 if basket else .67)
        if name.startswith('Hull'):
            # 舟の原点からの高さで濡れ跡を決め、舟を再配置したときも追従させる。
            delta=link(node('WorldPosition',-1600,760),node('Subtract',-1320,760),'A')
            link(node('ActorPositionWS',-1600,940),delta,'B')
            z=link(delta,node('ComponentMask',-1080,760,r=False,g=False,b=True,a=False),'')
            height=link(z,node('Multiply',-846,760,const_b=-.056),'A')
            grain=link(albedo,node('ComponentMask',-820,540,r=True,g=False,b=False,a=False),'')
            grain=link(grain,node('Multiply',-580,540,const_b=1.65),'A')
            edge=link(height,node('Add',-560,760,const_b=2.14),'A')
            mask=link(edge,node('Subtract',-310,760),'A')
            link(grain,mask,'B')
            mask=link(mask,node('Saturate',-100,760),'')
            damp=link(colored,node('Multiply',-320,-170),'A')
            link(node('Constant3Vector',-580,-380,constant=u.LinearColor(.21,.26,.29,1)),damp,'B')
            dry=colored
            colored=link(dry,node('LinearInterpolate',130,-80),'A')
            link(damp,colored,'B')
            link(mask,colored,'Alpha')
            rough=link(rough,node('LinearInterpolate',130,350,const_b=.43),'A')
            link(mask,rough,'Alpha')
        out(colored,'BASE_COLOR')
        out(normal,'NORMAL')
        out(rough,'ROUGHNESS')
        out(node('Constant',-350,490,r=.19 if basket else .27),'SPECULAR')
        ED.recompile_material(mat)
        save(mat)
        mats[name]=mat
    required={'Morning_Ferry':3,'Morning_Cart':5,'Morning_Basket0':3,'Morning_Basket1':3,'Morning_Rope0':1}
    applied={}
    for actor in actors:
        label=actor.get_actor_label()
        if label not in required:continue
        if label in applied or not str(actor.get_folder_path()).startswith('EVS/美術/第01章'):
            raise RuntimeError(label)
        comp=actor.static_mesh_component
        slots=comp.get_material_slot_names()
        comp.modify()
        done=[]
        for i,slot in enumerate(slots):
            name=str(slot)
            if label=='Morning_Ferry':name='Hull'+name
            if name not in mats:continue
            comp.set_material(i,mats[name])
            if comp.get_material(i)!=mats[name]:raise RuntimeError((label,name))
            done.append(name)
        applied[label]=len(done)
        log('木材',label,done)
    if applied!=required:raise RuntimeError((applied,required))
