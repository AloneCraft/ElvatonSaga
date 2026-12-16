"""既存の水面の第1章部分だけに適用するSingle Layer Waterの比較。"""
def build(u,name,scatter,absorb,roughness,strength,log):
    from ground_material import asset,ED
    mat=asset(name,u.Material,u.MaterialFactoryNew)
    ED.delete_all_material_expressions(mat)
    model,=[getattr(u.MaterialShadingModel,n) for n in dir(u.MaterialShadingModel) if n.replace('_','').lower()=='msmsinglelayerwater']
    mat.set_editor_property('blend_mode',u.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property('tangent_space_normal',False)
    def node(kind,x,y,**props):
        o=ED.create_material_expression(mat,getattr(u,'MaterialExpression'+kind),x,y)
        for k,v in props.items():o.set_editor_property(k,v)
        return o
    def wire(src,dst,pin=''):
        if not ED.connect_material_expressions(src,'',dst,pin):raise RuntimeError((src.get_name(),dst.get_name(),pin))
        return dst
    def op(kind,x,y,**pins):
        o=node(kind,x,y)
        for pin,v in pins.items():wire(v,o,pin)
        return o
    def scale(a,k,x,y):return wire(a,node('Multiply',x,y,const_b=k),'A')
    def color(rgb,x,y):return node('Constant3Vector',x,y,constant=u.LinearColor(*rgb,1))
    def output(a,k):
        if not ED.connect_material_property(a,'',getattr(u.MaterialProperty,'MP_'+k)):raise RuntimeError(k)
    # 定数のプロパティ変更中に未接続の水出力がコンパイルされるのを避ける。
    values=[color(scatter,-760,1000),color(absorb,-760,1240),node('Constant',-760,1490,r=.16),color((1.,1.,1.),-760,1680)]
    water=node('SingleLayerWaterMaterialOutput',-280,1200)
    pins=list(ED.get_material_expression_input_names(water))
    log('水の入力',list(map(str,pins)))
    if len(pins)!=4:raise RuntimeError(pins)
    for a,pin in zip(values,pins):
        wire(a,water,str(pin))
    output(color((.015,.029,.024),-500,-850),'BASE_COLOR')
    for k,r,y in [('ROUGHNESS',roughness,-620),('SPECULAR',.26,-445),('OPACITY',.065,-230)]:
        output(node('Constant',-500,y,r=r),k)
    # 共通の波の位相をゆっくりゆがめる。地形や水面の頂点は動かさない。
    pos=node('WorldPosition',-4200,0)
    time=node('Time',-4200,400)
    def wave(dx,dy,speed,y,warp=None):
        uv=op('DotProduct',-3490,y,A=pos,B=color((dx,dy,0),-3870,y-145))
        phase=op('Add',-3060,y,A=uv,B=scale(time,speed,-3470,y+135))
        if warp is not None:phase=op('Add',-2780,y,A=phase,B=warp)
        return wire(phase,node('Sine',-2500,y))
    warp=scale(wave(.0018,.0025,.074,-1050),.30,-2190,-1040)
    normal=color((0.,0.,1.),-2150,-670)
    for i,(dx,dy,rate,amp) in enumerate([(.007,.002,.25,.50),(.011,-.009,.32,.37),(-.004,.022,.53,.30),(.037,.013,.71,.21),(.018,-.061,.87,.14),(.091,.035,1.17,.08)]):
        y=i*380
        factor=amp*strength/(dx*dx+dy*dy)**.5
        a=wave(dx,dy,rate,y,warp)
        direction=color((factor*dx,factor*dy,0.),-2200,y+120)
        normal=op('Add',-1460+i*135,y,A=normal,B=op('Multiply',-1880,y,A=a,B=direction))
    if '-evswind' in u.SystemLibrary.get_command_line().lower().split():
        # 既存の法線を縦横で異なる縮尺にして移動。遠景の細波はミップと距離で減衰させる。
        from ground_material import mesh
        xy=wire(pos,node('ComponentMask',-4450,2640,r=True,g=True,b=False,a=False))
        flat=color((0.,0.,1.),-1900,4130)
        detail=op('Subtract',-1430,2390,A=normal,B=flat)
        wind=scale(detail,.21,-1170,2420)
        for j,(key,width,length,speed,amp) in enumerate([('HeavyMud',155.,765.,.056,.8),('IcelandicBoulder',371.,1390.,-.026,.43),('HeavyMud',2010.,6240.,.014,.25)]):
            if '-evssalvage' in u.SystemLibrary.get_command_line().lower().split():
                length=(271.,305.,2630.)[j]
                width=(184.,495.,1940.)[j]
            y=2740+j*520
            tex=mesh('T_'+key+'_N')
            mode='VIRTUAL_NORMAL' if tex.get_editor_property('virtual_texture_streaming') else 'NORMAL'
            st=op('Multiply',-3800,y,A=xy,B=node('Constant2Vector',-4090,y+140,r=1/width,g=1/length))
            uv=wire(st,node('Panner',-3400,y,speed_x=speed,speed_y=speed*.39),'Coordinate')
            sample=wire(uv,node('TextureSample',-3110,y,texture=tex,sampler_type=getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+mode)),'UVs')
            tangent=op('Subtract',-2690,y,A=sample,B=flat)
            grain=op('Multiply',-2110,y,A=tangent,B=color((amp*strength*2.7,amp*strength,0.),-2420,y+190))
            wind=op('Add',-890+j*170,y,A=wind,B=grain)
        distance=node('PixelDepth',-2300,4780)
        near=wire(scale(distance,-1/7000.,-2080,4780),node('Add',-1820,4780,const_b=1.),'A')
        fade=wire(near,node('Saturate',-1490,4780))
        weight=wire(scale(fade,.77,-1090,4700),node('Add',-800,4700,const_b=.23),'A')
        normal=op('Add',-240,4420,A=flat,B=op('Multiply',-470,4260,A=weight,B=wind))
    output(wire(normal,node('Normalize',-450,450)),'NORMAL')
    # 4入力の配線完了後にシェーディングモデルを切り替える。
    mat.set_editor_property('shading_model',model)
    ED.recompile_material(mat)
    return mat
