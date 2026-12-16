"""上流の急流専用。生成された水面の形と下流の表示状態は保持する。"""
def apply(u,actors,log):
    from ground_material import ED,asset,save,mesh
    river,=[o for o in actors if o.get_actor_label()=='EVS_RiverSurface_RIV-001641']
    comp,=river.get_components_by_class(u.DynamicMeshComponent)
    if comp.get_num_materials()!=1:
        raise RuntimeError('上流の材質スロットが変更されています')
    previous=comp.get_material(0)
    if not previous or previous.get_base_material().get_name() not in ('M_EvsWater','M_EvsCascade','M_EvsRapids'):
        raise RuntimeError(('未登録の水面材質',str(previous)))
    detail='-evsrapids' in u.SystemLibrary.get_command_line().lower().split()
    mat=asset('M_EvsRapids' if detail else 'M_EvsCascade',u.Material,u.MaterialFactoryNew)
    ED.delete_all_material_expressions(mat)
    mat.set_editor_property('blend_mode',u.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property('two_sided',True)
    def node(kind,x,y,**kw):
        o=ED.create_material_expression(mat,getattr(u,'MaterialExpression'+kind),x,y)
        for k,v in kw.items():o.set_editor_property(k,v)
        return o
    def link(a,b,pin=''):
        if not ED.connect_material_expressions(a,'',b,pin):raise RuntimeError(pin)
        return b
    def op(kind,x,y,**inputs):
        n=node(kind,x,y)
        for pin,a in inputs.items():link(a,n,pin)
        return n
    def scale(a,k,x,y):
        return link(a,node('Multiply',x,y,const_b=k),'A')
    def out(a,prop):
        if not ED.connect_material_property(a,'',getattr(u.MaterialProperty,'MP_'+prop)):raise RuntimeError(prop)
    pos=node('WorldPosition',-3400,100)
    # 川筋に垂直な座標と標高で投影する。落差の小さい区間では川沿いの距離も使う。
    cross=op('DotProduct',-2900,0,A=pos,B=node('Constant3Vector',-3300,-160,constant=u.LinearColor(.699,.715,0,1)))
    along=op('DotProduct',-2900,300,A=pos,B=node('Constant3Vector',-3300,350,constant=u.LinearColor(.40,-.39,1,1)))
    flow=op('AppendVector',-2640,50,A=cross,B=along)
    def current(period,width,speed,y):
        coords=op('Multiply',-2300,y,A=flow,B=node('Constant2Vector',-2620,y-170,r=1/width,g=1/period))
        uv=link(coords,node('Panner',-2000,y,speed_x=.002,speed_y=speed),'Coordinate')
        tex=mesh('T_IcelandicBoulder_A')
        mode='VIRTUAL_COLOR' if tex.get_editor_property('virtual_texture_streaming') else 'COLOR'
        sample=link(uv,node('TextureSample',-1690,y,texture=tex,sampler_type=getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+mode)),'UVs')
        return link(sample,node('ComponentMask',-1340,y,r=True,g=False,b=False,a=False))
    a=current(7200,1140,.14,-170)
    b=current(1930,460,.39,410)
    foam=link(scale(op('Add',-1090,100,A=a,B=b),1.34 if detail else 2.7,-880,100),node('Saturate',-690,100))
    def color(rgb,y):return node('Constant3Vector',-620,y,constant=u.LinearColor(*rgb,1))
    tint=op('LinearInterpolate',-260,-260,A=color((.038,.082,.079),-460),B=color((.52,.62,.61),-260),Alpha=foam)
    out(tint,'BASE_COLOR')
    out(scale(tint,.17 if detail else .32,-100,-40),'EMISSIVE_COLOR')
    alpha=link(scale(foam,.65,-400,250),node('Add',-160,250,const_b=.19),'A')
    if detail:
        from pathlib import Path
        from ground_chapter import read
        from math import hypot
        root=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
        line,=[r for r in read(root/'WorldData/W1/sketch.json')['rivers'] if r['id']=='RIV-001641']
        p,q,r=line['points']
        def normal(pt,other):
            dx=other['x']-pt['x']
            dy=other['y']-pt['y']
            length=hypot(dx,dy)
            return dy/length,-dx/length
        n0,n1=normal(p,q),normal(q,r)
        if n1[0]*(p['x']-q['x'])+n1[1]*(p['y']-q['y'])<0:
            raise RuntimeError('上流の曲がりの再確認が必要です')
        xy=link(pos,node('ComponentMask',-3280,1140,r=True,g=True,b=False,a=False))
        delta=op('Subtract',-2900,1100,A=xy,B=node('Constant2Vector',-3250,1340,r=q['x']*100,g=q['y']*100))
        offsets=[op('DotProduct',-2250,y,A=delta,B=node('Constant2Vector',-2640,y,r=nx,g=ny))
                 for (nx,ny),y in ((n0,980),(n1,1330))]
        distance=link(op('Min',-1940,1060,A=offsets[0],B=offsets[1]),node('Abs',-1700,1060))
        # 水面の幅の中で細かな筋を残しつつ岸際を透かす。
        taper=scale(distance,-4/(line['widthM']*50),-1400,1060)
        border=link(taper,node('Add',-1140,1060,const_b=2.35),'A')
        edge=link(op('Add',-810,950,A=border,B=scale(foam,1.74,-1140,780)),node('Saturate',-560,950))
        alpha=op('Multiply',-20,510,A=alpha,B=edge)
    out(link(alpha,node('DepthFade',80,250,fade_distance_default=42.),'Opacity'),'OPACITY')
    ED.recompile_material(mat)
    save(mat)
    comp.modify()
    comp.set_material(0,mat)
    if comp.get_material(0)!=mat:raise RuntimeError('上流の材質を適用できません')
    log('上流',river.get_actor_label(),mat.get_path_name())
