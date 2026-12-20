"""検証用コピーでだけ地表材質と連動するLandscape Grassを作る。"""
from pathlib import Path
import unreal as u

DEST = '/Game/Evs/Art/Ground/'
Q = '/Game/Evs/Art/Quixel/'
LIB = u.EditorAssetLibrary
ED = u.MaterialEditingLibrary
LAYERS = ('ForestFloor','Riverbed','RiverMoisture','Meadow','Trail','BankGrowth')
RECENT_WATER_SANDBAR = 'M_EvsSandbarRecentWater'
FERRY_SANDBAR = 'M_RiverStudy_be2f8dbad83c'
SETTLEMENT_GRASS = 'M_EvsSettlementKikuyu'


def asset(name, cls, factory):
    root = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
    if root.parts[-3:] != ('Work','Scratch','PaintLab') or '-unattended' not in u.SystemLibrary.get_command_line().lower():
        raise RuntimeError('検証コピー専用です')
    if LIB.does_asset_exist(DEST+name):
        obj = LIB.load_asset(DEST+name)
    else:
        obj = u.AssetToolsHelpers.get_asset_tools().create_asset(name, DEST.rstrip('/'), cls, factory())
    if not isinstance(obj, cls):
        raise RuntimeError(name)
    return obj


def save(obj):
    if not LIB.save_loaded_asset(obj,False):
        raise RuntimeError(obj.get_path_name())


def feathered_sandbar():
    """砂州の色と凹凸を引き継いで、頂点のアルファだけで外周を薄くする。"""
    root = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
    if root.parts[-3:] != ('Work','Scratch','PaintLab') or '-unattended' not in u.SystemLibrary.get_command_line().lower().split():
        raise RuntimeError('検証コピー専用です')
    name = DEST+'M_EvsSandbarBanksFeathered'
    prop = u.MaterialProperty.MP_OPACITY_MASK
    if LIB.does_asset_exist(name):
        mat = LIB.load_asset(name)
        if isinstance(mat,u.Material) and ED.get_material_property_input_node(mat,prop):
            return mat
        raise RuntimeError('砂州用の材質と名前が衝突しました')
    source = DEST+'M_EvsSandbarBanks'
    if not LIB.does_asset_exist(source):
        build(river_study=True,deposit=True,banks=True)
    mat = LIB.duplicate_asset(source,name)
    if not isinstance(mat,u.Material):
        raise RuntimeError('砂州の材質を複製できません')
    function = u.load_asset('/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA')
    if not function:
        raise RuntimeError('DitherTemporalAAが見つかりません')
    mat.set_editor_property('blend_mode',u.BlendMode.BLEND_MASKED)
    vertex = ED.create_material_expression(mat,u.MaterialExpressionVertexColor,-420,1620)
    mask = ED.create_material_expression(mat,u.MaterialExpressionMaterialFunctionCall,-220,1620)
    if not mask.set_material_function(function):
        raise RuntimeError('DitherTemporalAAを砂州の材質に割り当てられません')
    if not ED.connect_material_expressions(vertex,'A',mask,'Alpha Threshold'):
        raise RuntimeError('砂州の頂点アルファを接続できません')
    if not ED.connect_material_property(mask,'',prop):
        raise RuntimeError('砂州の外周をなじませるマスクを接続できません')
    ED.recompile_material(mat)
    save(mat)
    return mat


def recently_exposed_sandbar():
    """砂州の土の色と凹凸を使い、水が引いた跡だけ色と粗さを変える。"""
    name = RECENT_WATER_SANDBAR
    if LIB.does_asset_exist(DEST+name):
        return asset(name,u.Material,u.MaterialFactoryNew)
    source = feathered_sandbar()
    material = LIB.duplicate_asset(source.get_path_name(),DEST+name)
    if not isinstance(material,u.Material):
        raise RuntimeError(name)

    def node(kind,x,y,**properties):
        expression = ED.create_material_expression(material,getattr(u,'MaterialExpression'+kind),x,y)
        for key,value in properties.items():
            expression.set_editor_property(key,value)
        return expression

    def connect(source,target,pin='',output=''):
        if not ED.connect_material_expressions(source,output,target,pin):
            raise RuntimeError((source.get_name(),target.get_name(),pin))
        return target

    def binary(kind,x,y,a,b):
        return connect(b,connect(a,node(kind,x,y),'A'),'B')

    def scale(source,value,x,y):
        return connect(source,node('Multiply',x,y,const_b=value),'A')

    def constant(value,x,y):
        return node('Constant',x,y,r=value)

    xy = connect(node('WorldPosition',-2590,7520),
                 node('ComponentMask',-2360,7520,r=True,g=True,b=False,a=False))
    along = binary('DotProduct',-2110,7360,xy,node('Constant2Vector',-2360,7310,r=.7508,g=-.6605))
    across = binary('DotProduct',-2110,7580,xy,node('Constant2Vector',-2360,7670,r=.6605,g=.7508))
    meander = connect(scale(along,1/615.,-1910,7360),node('Sine',-1700,7360))
    shifted = binary('Add',-1440,7550,across,scale(meander,42.,-1660,7530))
    grooves = connect(scale(shifted,1/293.,-1230,7550),node('Sine',-1010,7550))
    variation = connect(scale(along,1/222.,-1920,7920),node('Sine',-1690,7920))
    irregular = binary('Add',-790,7620,grooves,scale(variation,.31,-1030,7850))
    damp = connect(scale(binary('Subtract',-550,7590,irregular,constant(.24,-770,7830)),
                         1.28,-330,7590),node('Saturate',-110,7590))
    masked = connect(damp,node('Multiply',150,7610),'A')
    damp = connect(node('VertexColor',-700,8020),masked,'B','A')
    strength = node('ScalarParameter',-140,8040,parameter_name='SedimentWetness',default_value=.82)
    damp = binary('Multiply',360,7620,damp,strength)
    for property_name,target in (
        (u.MaterialProperty.MP_BASE_COLOR,node('Constant3Vector',330,7810,constant=u.LinearColor(.48,.53,.50,1))),
        (u.MaterialProperty.MP_ROUGHNESS,constant(.33,330,8030)),
    ):
        dry = ED.get_material_property_input_node(material,property_name)
        if not dry:
            raise RuntimeError(str(property_name))
        wet = binary('Multiply',590,7800,dry,target) if property_name==u.MaterialProperty.MP_BASE_COLOR else target
        mix = node('LinearInterpolate',820,7620 if property_name==u.MaterialProperty.MP_BASE_COLOR else 7950)
        connect(dry,mix,'A')
        connect(wet,mix,'B')
        connect(damp,mix,'Alpha')
        if not ED.connect_material_property(mix,'',property_name):
            raise RuntimeError(str(property_name))
    ED.recompile_material(material)
    save(material)
    return material


def settlement_grass():
    """町の低草だけ、白く光る葉と根元の明度を抑える。"""
    root = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
    if root.parts[-3:] != ('Work','Scratch','PaintLab') or '-unattended' not in u.SystemLibrary.get_command_line().lower().split():
        raise RuntimeError('検証コピー専用です')
    path = DEST+SETTLEMENT_GRASS
    if LIB.does_asset_exist(path):
        return asset(SETTLEMENT_GRASS,u.Material,u.MaterialFactoryNew)
    material = LIB.duplicate_asset(Q+'Plants/M_KikuyuGrass_01',path)
    if not isinstance(material,u.Material):
        raise RuntimeError(path)
    for offset,name,tint in (
        (0,'BASE_COLOR',u.LinearColor(.44,.56,.35,1)),
        (400,'SUBSURFACE_COLOR',u.LinearColor(.25,.38,.19,1)),
    ):
        prop = getattr(u.MaterialProperty,'MP_'+name)
        old = ED.get_material_property_input_node(material,prop)
        color = ED.create_material_expression(material,u.MaterialExpressionConstant3Vector,100,260+offset)
        color.set_editor_property('constant',tint)
        if not old and name=='SUBSURFACE_COLOR':
            if not ED.connect_material_property(color,'',prop):
                raise RuntimeError(name)
            continue
        multiply = ED.create_material_expression(material,u.MaterialExpressionMultiply,360,120+offset)
        if not (old and ED.connect_material_expressions(old,'',multiply,'A')
                and ED.connect_material_expressions(color,'',multiply,'B')
                and ED.connect_material_property(multiply,'',prop)):
            raise RuntimeError(name)
    for offset,name,value in ((0,'ROUGHNESS',.87),(200,'SPECULAR',.12)):
        amount = ED.create_material_expression(material,u.MaterialExpressionConstant,360,920+offset)
        amount.set_editor_property('r',value)
        if not ED.connect_material_property(amount,'',getattr(u.MaterialProperty,'MP_'+name)):
            raise RuntimeError(name)
    ED.recompile_material(material)
    save(material)
    return material


def mesh(name):
    obj = u.load_asset(Q+name)
    if not obj:
        raise RuntimeError(name)
    return obj


def variety(path,density,low,high,far,flatten=1.):
    item = u.GrassVariety()
    item.set_editor_property('grass_mesh',mesh(path) if isinstance(path,str) else path)
    for key,value in [('grass_density',float(density)),('start_cull_distance',int(far*.7)),('end_cull_distance',far)]:
        field = item.get_editor_property(key)
        field.set_editor_property('default',value)
        item.set_editor_property(key,field)
    item.set_editor_property('use_grid',False)
    item.set_editor_property('align_to_surface',True)
    item.set_editor_property('random_rotation',True)
    def interval(lo,hi):
        field = u.FloatInterval()
        field.import_text('(Min=%f,Max=%f)'%(lo,hi))
        return field
    item.set_editor_property('scale_x',interval(low,high))
    if flatten != 1.:
        item.set_editor_property('scaling',u.GrassScaling.LOCK_XY)
        item.set_editor_property('scale_z',interval(low*flatten,high*flatten))
    return item


def grass(name, specs):
    obj = asset('GT_'+name,u.LandscapeGrassType,u.LandscapeGrassTypeFactory)
    obj.set_editor_property('grass_varieties',[variety(*row) for row in specs])
    save(obj)
    entry=u.GrassInput()
    entry.set_editor_property('name',name)
    entry.set_editor_property('grass_type',obj)
    return entry


def sediment(kinds=('Sand','Gravel')):
    folder=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()/'Sediment'
    textures={}
    for kind in kinds:
        for suffix in ('A','N'):
            key='T_Evs'+kind+'_'+suffix
            path=DEST+'Sediment/'+key
            imported=not LIB.does_asset_exist(path)
            if imported:
                task=u.AssetImportTask()
                for k,v in dict(filename=str(folder/(key+'.tga')),destination_path=DEST+'Sediment',automated=True,save=False,replace_existing=False).items():
                    task.set_editor_property(k,v)
                u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
            tex=LIB.load_asset(path)
            if not tex:raise RuntimeError(path)
            compression=(u.TextureCompressionSettings.TC_NORMALMAP if suffix=='N'
                         else u.TextureCompressionSettings.TC_DEFAULT)
            changed=imported
            for property_name,expected in (('srgb',suffix=='A'),('compression_settings',compression)):
                if tex.get_editor_property(property_name)!=expected:
                    tex.set_editor_property(property_name,expected)
                    changed=True
            if changed:
                save(tex)
            textures[key]=tex
    return textures


def build(woodland=False, river_study=False, deposit=False, stone=False, banks=False):
    # 試験材質は構築途中のノードを再コンパイルしない。同じ入力なら保存済みを読む。
    name='M_EvsRiverStone' if stone else 'M_EvsGround'
    layered=river_study or woodland or stone
    if banks:
        if not deposit or not river_study or stone:
            raise ValueError('砂州の材質専用')
        name='M_EvsSandbarBanks'
    elif river_study:
        from hashlib import sha256
        key=sha256(Path(__file__).read_bytes()+bytes([woodland,deposit,stone])).hexdigest()[:12]
        name='M_RiverStudy_'+key
        if LIB.does_asset_exist(DEST+name):
            cached=LIB.load_asset(DEST+name)
            if not isinstance(cached,u.Material):
                raise RuntimeError(name)
            return cached
    mat = asset(name,u.Material,u.MaterialFactoryNew)
    grains=sediment() if layered else {}
    ED.delete_all_material_expressions(mat)
    def node(kind,x,y,**params):
        n = ED.create_material_expression(mat,getattr(u,'MaterialExpression'+kind),x,y)
        for key,val in params.items():
            n.set_editor_property(key,val)
        return n

    def link(a,b,pin='',source=''):
        if not ED.connect_material_expressions(a,source,b,pin):
            raise ValueError((a.get_name(),source,b.get_name(),pin))
        return b

    def output(a,prop):
        if not ED.connect_material_property(a,'',getattr(u.MaterialProperty,'MP_'+prop)):
            raise ValueError(prop)

    def op(kind,x,y,**inputs):
        obj=node(kind,x,y)
        for key,item in inputs.items():
            link(item,obj,key)
        return obj

    def blend(a,b,t,x,y):
        return op('LinearInterpolate',x,y,A=a,B=b,Alpha=t)

    def scale(a,value,x,y):
        return link(a,node('Multiply',x,y,const_b=value),'A')

    def inv(a,x,y):
        return link(a,node('OneMinus',x,y))

    def sample(key,period,x,y,normal=False,coords=None):
        label='T_'+key+('_N' if normal else '_A')
        t = grains.get(label) or mesh(label)
        uv=scale(xy,1./period,x-230,y) if coords is None else coords
        mode=('VIRTUAL_' if t.get_editor_property('virtual_texture_streaming') else '')+('NORMAL' if normal else 'COLOR')
        sampler=getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+mode)
        return link(uv,node('TextureSample',x,y,texture=t,sampler_type=sampler),'UVs')

    pos=node('WorldPosition',-3500,-900)
    xy=link(pos,node('ComponentMask',-3300,-900,r=True,g=True,b=False,a=False))
    if stone:
        # 岩の色は面の向きに応じて三方向から投影し、UVの極で模様が伸びるのを防ぐ。
        uv=node('TextureCoordinate',-3500,100)
        def local(key,period,x,y,normal=False):
            shifted=op('Add',x-300,y-220,A=scale(uv,period,x-700,y-160),
                       B=node('Constant2Vector',x-720,y-360,r=.5-period*.5,g=.5-period*.5))
            return sample(key,period,x,y,normal,shifted)
        rand=node('PerInstanceRandom',-3400,600)
        tone=blend(node('Constant3Vector',-3100,400,constant=u.LinearColor(.29,.33,.39,1)),
                   node('Constant3Vector',-3100,630,constant=u.LinearColor(1.02,.99,.91,1)),rand,-2700,450)
        n=link(node('PixelNormalWS',-3500,-1500),node('Abs',-3260,-1500))
        # 法線の各軸の二乗を使う。単位法線なので重みの和は1。
        weights=op('Multiply',-3090,-1500,A=n,B=n)
        projected=[]
        for i,(uv_axes,axis) in enumerate((('yz','x'),('xz','y'),('xy','z'))):
            y=-1520-i*420
            masks=dict(zip('rgba',(c in uv_axes for c in 'xyzw')))
            uv_plane=link(pos,node('ComponentMask',-2980,y,**masks))
            rock=sample('HovsBeachRock',17.,-2410,y,coords=scale(uv_plane,1/17.,-2730,y))
            w=link(weights,node('ComponentMask',-2390,y+200,**dict(zip('rgba',(c==axis for c in 'xyzw')))))
            projected.append(op('Multiply',-2070,y,A=rock,B=w))
        rock=op('Add',-1710,-1600,A=projected[0],B=op('Add',-1910,-1930,A=projected[1],B=projected[2]))
        dry=blend(rock,local('EvsSand',1.3,-2500,-370),
                  node('Constant',-2400,520,r=.24),-2060,170)
        colored=op('Multiply',-1690,280,A=dry,B=tone)
        # 低い場所に湿りを残し、砂の上に露出した上面で鏡面反射を抑える。
        z=link(pos,node('ComponentMask',-2550,890,r=False,g=False,b=True,a=False))
        height=link(z,node('Subtract',-2130,860,const_b=1720.),'A')
        pools=inv(link(scale(height,.067,-1800,820),node('Saturate',-1550,840)),-1290,840)
        if not river_study:pools=scale(rand,.37,-1250,930)
        output(blend(colored,scale(colored,.62,-1280,410),pools,-650,250),'BASE_COLOR')
        output(blend(node('Constant',-940,620,r=.68),node('Constant',-940,740,r=.38),pools,-470,640),'ROUGHNESS')
        output(node('Constant',-320,880,r=.24),'SPECULAR')
        detail=local('HovsBeachRock',.53,-2310,-860,True)
        output(link(blend(node('Constant3Vector',-1600,-480,constant=u.LinearColor(0,0,1,1)),
                     detail,node('Constant',-1600,-250,r=.13),-1110,-370),node('Normalize',-570,-340)),'NORMAL')
        ED.recompile_material(mat)
        save(mat)
        return mat
    forest,bed,moist,field,trail,bank=([node("Constant",-3150,1100+i*180,r=v) for i,v in enumerate((0.,1.,1.,0.,0.,0.))] if deposit else [node('LandscapeLayerSample',-3150,1100+i*180,parameter_name=name)
                                      for i,name in enumerate(LAYERS)])
    # 濡れた地面は暗く、川筋を優先する。縮尺の異なる同一素材で反復を和らげる。
    ground=sample('ForestGround',257,-2700,-1100)
    large=sample('ForestGround',1813,-2700,-700)
    variation=link(large,node('ComponentMask',-2200,-700,r=True,g=False,b=False,a=False),'','RGB')
    grit=sample('HovsBeachRock',109,-2700,400)
    mud=sample('HeavyMud',208,-2700,-200)
    plain=blend(ground,large,node('Constant',-2130,-1060,r=.19),-1830,-900)
    tint=node('Constant3Vector',-1720,-1280,constant=u.LinearColor(.63,.86,.42,1))
    greens=op('Multiply',-1470,-1250,A=plain,B=tint)
    leaf=blend(plain,greens,field,-1250,-980)
    soil=blend(leaf,scale(ground,.76,-1610,-580),forest,-1020,-700)
    path=blend(mud,grit,node('Constant',-2050,40,r=.27),-1790,-120)
    track=blend(soil,path,trail,-760,-460)
    amount=link(scale(variation,1.65,-1780,430),node('Saturate',-1530,430))
    river=blend(mud,grit,amount,-1250,160)
    if layered:
        # 流れに直交する距離に応じて砂利の帯を作り、泥の細部で縁を崩す。
        axis=node('Constant2Vector',-3450,4150,r=.6605,g=.7508)
        across=op('DotProduct',-3120,4080,A=xy,B=axis)
        ripple=link(scale(across,.0031,-2940,4080),node('Sine',-2690,4080))
        mask=link(mud,node('ComponentMask',-2720,4320,r=True,g=False,b=False,a=False),'','RGB')
        shift=op('Add',-2370,4080,A=scale(ripple,.33,-2590,3950),B=scale(mask,2.2,-2570,4390))
        mix=link(op('Add',-2140,4100,A=shift,B=scale(variation,1.35,-2330,4430)),node('Saturate',-1910,4100))
        sand=sample('EvsSand',102.4,-2880,4600)
        gravel=sample('EvsGravel',102.4,-2880,5010)
        # 細かな砂にも小石が混じり、砂利が密な筋には少量の砂を残す。
        mix=blend(node('Constant',-2130,4750,r=.49),node('Constant',-2130,4830,r=.97),mix,-1930,4530)
        sediment_rgb=blend(sand,gravel,mix,-1800,4710)
        river=blend(river,sediment_rgb,node('Constant',-1600,4390,r=.73),-1300,4500)
    base=blend(track,river,bed,-480,-140)
    if woodland and not river_study and '-evscascade' in u.SystemLibrary.get_command_line().lower().split():
        # 急斜面では水平方向と高さを組にして投影。平らな場所では元の色を保つ。
        z=link(pos,node('ComponentMask',-3450,10020,r=False,g=False,b=True,a=False))
        up=link(node('PixelNormalWS',-3490,10320),node('ComponentMask',-3190,10320,r=False,g=False,b=True,a=False))
        steep=link(scale(inv(link(up,node('Abs',-2960,10320)),-2700,10320),3.5,-2480,10320),node('Saturate',-2250,10320))
        high=link(scale(link(z,node('Subtract',-3190,10020,const_b=2550.),'A'),.001,-2930,10020),node('Saturate',-2640,10020))
        mask=op('Multiply',-1940,10200,A=steep,B=high)
        lateral=op('DotProduct',-3030,10800,A=xy,B=node('Constant2Vector',-3410,10920,r=.661,g=.751))
        plane=op('AppendVector',-2770,10800,A=lateral,B=z)
        face=sample('IcelandicBoulder',1,-2140,10800,coords=scale(plane,1/1430.,-2450,10800))
        macro=sample('IcelandicBoulder',1,-2140,11200,coords=scale(plane,1/8120.,-2450,11200))
        cliffs=blend(face,macro,node('Constant',-1880,11050,r=.46),-1550,10800)
        base=blend(base,cliffs,mask,-840,10500)
    wet=op('Max',-1150,830,A=moist,B=scale(bed,.38,-1420,910) if woodland else bed)
    if banks:
        # 川の横断距離から湿った筋を作り、泥の色で境界を崩す。
        origin=node('Constant2Vector',-3690,6340,r=-92100,g=-299763.3)
        offset=op('Subtract',-3450,6340,A=xy,B=origin)
        cross=op('DotProduct',-3150,6430,A=offset,B=node('Constant2Vector',-3450,6500,r=.6605,g=.7508))
        along=op('DotProduct',-3150,6190,A=offset,B=node('Constant2Vector',-3450,6120,r=.7508,g=-.6605))
        bend=scale(link(scale(along,.0009,-2910,6130),node('Sine',-2670,6130)),37.,-2440,6130)
        width=scale(op('Add',-2210,6400,A=cross,B=bend),.0052,-1960,6400)
        patch=link(mud,node('ComponentMask',-2450,6670,r=True,g=False,b=False,a=False),'','RGB')
        broken=op('Add',-1460,6400,A=link(width,node('Abs',-1710,6400)),B=scale(patch,.71,-1690,6650))
        line=inv(link(broken,node('Saturate',-1210,6400)),-980,6400)
        extent=link(scale(link(along,node('Abs',-2040,5920)),.00084,-1810,5920),node('Saturate',-1590,5920))
        damp=op('Multiply',-710,6410,A=scale(line,1.25,-730,6330),B=inv(extent,-1190,5920))
        output(blend(scale(base,.68,-570,-280),scale(mud,.36,-570,-430),damp,-280,-240),'BASE_COLOR')
        output(blend(node('Constant',-650,680,r=.84),node('Constant',-650,820,r=.34),damp,-230,650),'ROUGHNESS')
        output(node('Constant',-340,950,r=.28),'SPECULAR')
    else:
        output(blend(base,scale(base,.68,-240,-280),wet,0,-150),'BASE_COLOR')
    if not banks and woodland and not river_study:
        patch=link(scale(variation,3.2,-1490,1980),node('Saturate',-1220,1980))
        damp=op('Multiply',-300,2010,A=wet,B=patch)
        output(blend(node('Constant',-650,680,r=.85),node('Constant',-650,820,r=.39),damp,-230,650),'ROUGHNESS')
        output(node('Constant',-340,950,r=.26),'SPECULAR')
    elif not banks and river_study:
        # 冠水域から露出した低い窪みに湿りを残す。高さは試験地点のcm値。
        z=link(pos,node('ComponentMask',-1890,2220,r=False,g=False,b=True,a=False))
        lift=link(z,node('Subtract',-1610,2220,const_b=1720.),'A')
        low=inv(link(scale(lift,.019,-1350,2220),node('Saturate',-1110,2220)),-860,2220)
        patch=link(scale(variation,3.2,-1490,1980),node('Saturate',-1220,1980))
        pools=op('Multiply',-570,2060,A=low,B=patch)
        damp=op('Multiply',-300,2010,A=wet,B=pools)
        output(blend(node('Constant',-650,680,r=.84),node('Constant',-650,820,r=.37),damp,-230,650),'ROUGHNESS')
        output(node('Constant',-340,950,r=.28),'SPECULAR')
    elif not banks:
        output(blend(node('Constant',-650,680,r=.88),node('Constant',-650,820,r=.33),wet,-230,650),'ROUGHNESS')
    normal=sample('ForestGround',257,-2450,2460,True)
    wet_n=sample('HeavyMud',208,-2450,2930,True)
    rock_n=sample('HovsBeachRock',109,-2450,3400,True)
    ground_n=blend(normal,wet_n,trail,-1690,2480)
    river_n=blend(wet_n,rock_n,amount,-1690,3030)
    if layered:
        fine=blend(sample('EvsSand',102.4,-2820,5450,True),sample('EvsGravel',102.4,-2820,5870,True),mix,-1740,5540)
        river_n=blend(river_n,fine,node('Constant',-1600,5140,r=.82),-1300,5310)
    output(link(blend(ground_n,river_n,bed,-1250,2730),node('Normalize',-600,2750)),'NORMAL')
    if deposit:
        ED.recompile_material(mat)
        save(mat)
        return mat
    free=op('Multiply',-2050,1400,A=inv(trail,-2450,1650),B=inv(bed,-2450,1250))
    gravel_weight=bed
    if woodland:
        from ground_chapter import shingle_boxes,read
        from surface import terrain
        project=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
        spacing=terrain(read(project/'WorldData/W1/world.json'))['spacing']
        for index,(center,(c,s),extents) in enumerate(shingle_boxes(Path(__file__).parent/'Registration',spacing)):
            row=6500+index*1300
            origin=node('Constant2Vector',-3500,row,r=center[0]*100,g=center[1]*100)
            local_xy=op('Subtract',-3190,row,A=xy,B=origin)
            axes=[]
            for side,(ax,ay) in enumerate(((c,s),(-s,c))):
                y=row+side*470
                axis=node('Constant2Vector',-3160,y+230,r=ax,g=ay)
                coord=op('DotProduct',-2810,y,A=local_xy,B=axis)
                dist=link(coord,node('Abs',-2570,y))
                axes.append(link(dist,node('Subtract',-2350,y,const_b=100*extents[side]),'A'))
            outside=op('Max',-1980,row,A=axes[0],B=axes[1])
            fade=link(scale(outside,.01,-1740,row),node('Saturate',-1470,row))
            gravel_weight=op('Multiply',-1150,row,A=gravel_weight,B=fade)
    kik='Plants/SM_CloverVarieties_02' if woodland else 'Plants/SM_KikuyuGrass_01'
    entries=[
        ('Meadow',op('Multiply',-1410,1210,A=op('Multiply',-1740,1150,A=field,B=free),B=inv(forest,-1950,940)),
         [(kik,240,.48,1.04,4400)]),
        ('Understory',op('Multiply',-1430,1490,A=forest,B=free),
         [(kik,275,.43,1.18,4900),('Plants/SM_Elderberry_02',15,.24,.61,6100)]),
        ('Shore',op('Multiply',-1430,1750,A=bank,B=free),
         [(kik,360,.7,1.45,5400),('Plants/SM_Elderberry_05',9,.24,.48,5500)]),
        ('Shingle',gravel_weight,[('SM_HovsBeachRock',460,.034,.104,3250,.57),
                          ('SM_HovsBeachRock',62,.11,.26,5300,.65)])]
    if woodland:
        # 検証用の軽量化済み素材一式が揃った段階で有効にする。欠落は読み込み時に中断。
        # 標準ペイントの川底の重みを、角石と自作の丸石・細砂利で共有する。
        stone_mat=build(stone=True)
        for i in range(4):
            key='SM_EvsWaterworn_v2_'+str(i) if i<3 else 'SM_EvsGrit_0'
            obj=LIB.load_asset(DEST+'Sediment/'+key+'/StaticMeshes/'+key)
            if not isinstance(obj,u.StaticMesh):raise RuntimeError(key)
            obj.set_material(0,stone_mat)
            save(obj)
            spec=(obj,650,.018,.112,2700,.81) if i<3 else (obj,5400,.005,.023,680,.85)
            entries[3][2].append(spec)
        entries[0][2].append(('Plants/SM_BeechFern_04',42,.52,1.12,2700))
        entries[1][2].extend([
            ('Plants/SM_BeechFern_04',56,.77,1.65,3600),
            # 地表すれすれの視点でも株が画面を覆いすぎない大きさにする。
            ('Plants/SM_BeechFern_15',68,.82,1.38,3950),
            ('Plants/SM_DeadLeaves_04',340,.78,1.9,1400),
            ('Plants/SM_DeadLeaves_10',286,.88,1.72,1350)])
        entries[2][2].append(('Plants/SM_BeechFern_15',82,.75,1.30,3400))
    output_node=node('LandscapeGrassOutput',-540,1440)
    output_node.set_editor_property('grass_types',[grass(name,items) for name,_,items in entries])
    for name,weight,_ in entries:
        link(weight,output_node,name)
    ED.recompile_material(mat)
    save(mat)
    return mat
