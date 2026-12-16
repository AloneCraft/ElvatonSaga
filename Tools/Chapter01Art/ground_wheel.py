"""赤い車輪の元のメッシュと位置を保持し、濡れた木部・鉄輪を検証する。"""
def fit(u,actors,log,worn=False):
    from ground_material import ED,asset,mesh
    wheel,=[a for a in actors if a.get_actor_label()=='Morning_Wheel']
    comp=wheel.static_mesh_component
    slots=list(map(str,comp.get_material_slot_names()))
    log('車輪の材質',slots)
    if not {'Crimson','Iron','Cedar'}<=set(slots):raise RuntimeError(slots)
    for slot in ('Crimson','Iron','Cedar'):
        iron=slot=='Iron'
        mat=asset(('M_EvsWorn' if worn else 'M_EvsWheel')+slot,u.Material,u.MaterialFactoryNew)
        ED.delete_all_material_expressions(mat)
        def node(kind,x,y,**kw):
            n=ED.create_material_expression(mat,getattr(u,'MaterialExpression'+kind),x,y)
            for k,v in kw.items():n.set_editor_property(k,v)
            return n
        def link(a,b,pin=''):
            if not ED.connect_material_expressions(a,'',b,pin):raise RuntimeError(pin)
            return b
        def op(kind,x,y,**inputs):
            b=node(kind,x,y)
            for k,v in inputs.items():link(v,b,k)
            return b
        def scale(a,k,x,y):return link(a,node('Multiply',x,y,const_b=k),'A')
        def out(a,prop):
            if not ED.connect_material_property(a,'',getattr(u.MaterialProperty,'MP_'+prop)):raise RuntimeError(prop)
        def rgb(x,y,r,g,b):return node('Constant3Vector',x,y,constant=u.LinearColor(r,g,b,1))
        local=op('Subtract',-2900,0,A=node('WorldPosition',-3400,0),B=node('ActorPositionWS',-3400,280))
        z=link(local,node('ComponentMask',-2560,630,r=False,g=False,b=True,a=False))
        first=op('DotProduct',-2440,-300,A=local,B=rgb(-2770,-470,.016,.006,.004))
        second=op('DotProduct',-2440,150,A=local,B=rgb(-2770,300,-.006,.016,.015))
        uv=op('AppendVector',-2080,-150,A=first,B=second)
        tex=mesh('T_IcelandicBoulder_A' if iron else 'T_OldWoodenBoards_A')
        mode='VIRTUAL_COLOR' if tex.get_editor_property('virtual_texture_streaming') else 'COLOR'
        sample=link(uv,node('TextureSample',-1750,-160,texture=tex,sampler_type=getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+mode)),'UVs')
        grain=link(sample,node('ComponentMask',-1380,-110,r=True,g=False,b=False,a=False))
        tint={'Iron':(.48,.39,.30),'Crimson':(2.1,.145,.087),'Cedar':(1.1,.88,.68)}[slot]
        if worn:
            tint={'Iron':(1.2,.79,.51),'Crimson':(.73,.082,.054),'Cedar':(1.27,.99,.76)}[slot]
        base=op('Multiply',-980,-420,A=sample,B=rgb(-1250,-600,*tint))
        if worn and slot=='Crimson':
            # 木の繊維と不規則な擦れで赤い塗膜の下地を出す。
            wear=mesh('T_IcelandicBoulder_A')
            fmt='VIRTUAL_COLOR' if wear.get_editor_property('virtual_texture_streaming') else 'COLOR'
            patch=link(scale(uv,1.87,-1920,-980),node('TextureSample',-1640,-980,texture=wear,sampler_type=getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+fmt)),'UVs')
            red=link(patch,node('ComponentMask',-1360,-980,r=True,g=False,b=False,a=False))
            amount=op('Add',-1060,-960,A=scale(red,11.,-1240,-1160),B=scale(grain,4.5,-1220,-790))
            mask=link(link(amount,node('Add',-830,-920,const_b=-2.05),'A'),node('Saturate',-625,-920))
            base=op('LinearInterpolate',-510,-530,A=base,B=scale(sample,.74,-865,-710),Alpha=mask)
        height=link(scale(z,-.28,-1660,640),node('Add',-1380,650,const_b=1.04),'A')
        wet=link(op('Subtract',-1040,690,A=height,B=scale(grain,1.35,-1330,410)),node('Saturate',-795,650))
        dark=scale(base,.57 if worn else .36,-710,-170)
        out(op('LinearInterpolate',-350,-240,A=base,B=dark,Alpha=wet),'BASE_COLOR')
        out(op('LinearInterpolate',-350,430,A=node('Constant',-740,240,r=.46 if iron else .69),B=node('Constant',-740,410,r=.18),Alpha=wet),'ROUGHNESS')
        out(node('Constant',-350,720,r=(.31 if worn else .72) if iron else 0.),'METALLIC')
        ED.recompile_material(mat)
        comp.set_material(slots.index(slot),mat)
        if comp.get_material(slots.index(slot))!=mat:raise RuntimeError(slot)
