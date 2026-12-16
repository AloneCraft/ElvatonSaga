"""湖を共有するメッシュのうち、第1章の水面だけを選んで水深と波紋を試す。"""
def preview(u,actors,log,save=False,verify=False,expected='M_EvsLakeStudy'):
    from ground_material import ED,asset,mesh
    lake,=[a for a in actors if a.get_actor_label()=='EVS_LakeSurface_LAKES']
    comp,=lake.get_components_by_class(u.DynamicMeshComponent)
    base=comp.get_material(0)
    if comp.get_num_materials()!=(2 if verify else 1) or base.get_base_material().get_name()!='M_EvsWater' or lake.get_actor_enable_collision():
        raise RuntimeError('湖の登録内容が変更されています')
    if max(map(abs,lake.get_actor_location().to_tuple()))>0.1:raise RuntimeError('湖の座標系が異なります')
    water=comp.get_dynamic_mesh()
    box=u.Box(u.Vector(-83000,-335000,-1000),u.Vector(-53500,-303000,9000))
    log('範囲',str(box))
    lib=u.GeometryScript_MeshSelection
    result=lib.select_mesh_elements_in_box(water,box)
    sel=result[-1] if isinstance(result,tuple) else result
    kind,n=lib.get_mesh_selection_info(sel)
    log('湖の選択',str(kind),n)
    if not 0<n<12000:raise RuntimeError('選択範囲が不正です')
    if verify:
        if comp.get_material(1).get_name()!=expected:raise RuntimeError('湖面の材質が不一致')
        chosen=lib.select_mesh_elements_by_material_id(water,1)
        faces=chosen[-1] if isinstance(chosen,tuple) else chosen
        union=lib.combine_mesh_selections(sel,faces)
        if lib.get_mesh_selection_info(faces)[1]!=n or lib.get_mesh_selection_info(union)[1]!=n:
            raise RuntimeError('水面の適用範囲が不一致')
        log('湖面の三角形と元の材質を再照合',n)
        return
    if save:
        lake.modify()
        comp.modify()
        water.modify()
    mat=asset('M_EvsLakeStudy',u.Material,u.MaterialFactoryNew)
    ED.delete_all_material_expressions(mat)
    mat.set_editor_property('blend_mode',u.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property('two_sided',True)
    mat.set_editor_property('shading_model',u.MaterialShadingModel.MSM_UNLIT)
    def node(kind,x,y,**props):
        obj=ED.create_material_expression(mat,getattr(u,'MaterialExpression'+kind),x,y)
        for k,v in props.items():obj.set_editor_property(k,v)
        return obj
    def wire(a,b,pin=''):
        if not ED.connect_material_expressions(a,'',b,pin):raise RuntimeError((str(b),pin))
        return b
    def op(kind,x,y,**pins):
        obj=node(kind,x,y)
        for k,v in pins.items():wire(v,obj,k)
        return obj
    def times(a,k,x,y):
        return wire(a,node('Multiply',x,y,const_b=k),'A')
    def rgb(col,y):
        return node('Constant3Vector',-1150,y,constant=u.LinearColor(*col,1))
    pos=wire(node('WorldPosition',-3600,0),node('ComponentMask',-3380,0,r=True,g=True,b=False,a=False))
    tex=mesh('T_IcelandicBoulder_A')
    mode='VIRTUAL_COLOR' if tex.get_editor_property('virtual_texture_streaming') else 'COLOR'
    def ripple(a,b,vx,vy,y):
        coords=op('Multiply',-3080,y,A=pos,B=node('Constant2Vector',-3320,y+200,r=1/a,g=1/b))
        uv=wire(coords,node('Panner',-2790,y,speed_x=vx,speed_y=vy),'Coordinate')
        pic=wire(uv,node('TextureSample',-2470,y,texture=tex,sampler_type=getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+mode)),'UVs')
        return wire(pic,node('ComponentMask',-2180,y,r=True,g=False,b=False,a=False))
    wave=op('Add',-1890,0,A=ripple(225,1260,.052,.012,-420),B=ripple(370,945,-.034,.017,140))
    grazing=node('Fresnel',-1800,440,exponent=3.2,base_reflect_fraction=.035)
    sky=wire(op('Add',-1230,50,A=times(wave,.47,-1540,-160),B=grazing),node('Saturate',-990,40))
    tint=op('LinearInterpolate',-560,0,A=rgb((.011,.037,.033),-470),B=rgb((.104,.174,.186),-260),Alpha=sky)
    fade=node('DepthFade',-590,360,fade_distance_default=104.)
    for obj,prop in [(tint,'EMISSIVE_COLOR'),(fade,'OPACITY')]:
        if not ED.connect_material_property(obj,'',getattr(u.MaterialProperty,'MP_'+prop)):raise RuntimeError(prop)
    ED.recompile_material(mat)
    lib=u.GeometryScript_Materials
    enable,=[getattr(lib,k) for k in dir(lib) if k.replace('_','').lower()=='enablematerialids']
    enable(water)
    lib.set_material_id_for_mesh_selection(water,sel,1)
    comp.set_material(1,mat)
    if comp.get_material(1)!=mat or comp.get_material(0)!=base:raise RuntimeError('湖の材質割当が異なります')
    if save:
        from ground_material import save as store_material
        store_material(mat)
    log('湖面試験',mat.get_path_name())
