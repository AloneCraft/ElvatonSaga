"""章の地形のうち、高い斜面だけ岩盤の投影と陰影を切り替える。"""
def prepare(u,mat):
    ed=u.MaterialEditingLibrary
    P=u.MaterialProperty
    color=ed.get_material_property_input_node(mat,P.MP_BASE_COLOR)
    normal=ed.get_material_property_input_node(mat,P.MP_NORMAL)
    if not color or not normal:raise RuntimeError('地表の入力なし')
    def node(kind,x,y,**kw):
        n=ed.create_material_expression(mat,getattr(u,'MaterialExpression'+kind),x,y)
        for k,v in kw.items():n.set_editor_property(k,v)
        return n
    def link(a,n,pin=''):
        if not ed.connect_material_expressions(a,'',n,pin):raise ValueError((n.get_name(),pin))
        return n
    def op(kind,x,y,**kw):
        n=node(kind,x,y)
        for k,v in kw.items():link(v,n,k)
        return n
    def scale(a,f,x,y):return link(a,node('Multiply',x,y,const_b=f),'A')
    def clamp(a,x,y):return link(a,node('Saturate',x,y))
    def out(a,p):
        if not ed.connect_material_property(a,'',p):raise RuntimeError(str(p))
    def vector(values,x,y):return node('Constant3Vector',x,y,constant=u.LinearColor(*values,1))
    def mix(a,b,c,x,y):return op('LinearInterpolate',x,y,A=a,B=b,Alpha=c)
    pos=node('WorldPosition',-4800,12400)
    z=link(pos,node('ComponentMask',-4410,12400,r=False,g=False,b=True,a=False))
    height=clamp(scale(link(z,node('Subtract',-4060,12400,const_b=2600.),'A'),1/1050.,-3810,12400),-3530,12400)
    neutral=vector((0.,0.,1.),-1790,12400)
    def flatten():
        out(link(mix(normal,neutral,height,-1340,12400),node('Normalize',-1040,12400)),P.MP_NORMAL)
        ed.recompile_material(mat)
    def rock():
        tex=u.load_asset('/Game/Evs/Art/Quixel/T_IcelandicBoulder_A')
        mode='VIRTUAL_COLOR' if tex.get_editor_property('virtual_texture_streaming') else 'COLOR'
        def layer(axis,vertical,period,y):
            def dot(v,dy):return op('DotProduct',-3980,y+dy,A=pos,B=vector(v,-4410,y+dy+100))
            uv=op('AppendVector',-3590,y,A=dot(axis,0),B=dot(vertical,260))
            return link(scale(uv,1/period,-3270,y),node('TextureSample',-2930,y,texture=tex,sampler_type=getattr(u.MaterialSamplerType,'SAMPLERTYPE_'+mode)),'UVs')
        # 水平面に対して斜めの二方向と、さらに大きな地層の色を重ねる。
        a=layer((.71,.704,.16),(-.17,.31,.94),2610,13000)
        b=layer((-.56,.83,-.28),(.41,-.09,1.),4390,13700)
        large=layer((.95,.32,.06),(-.36,.52,1.),13780,14400)
        red=link(large,node('ComponentMask',-2430,14500,r=True,g=False,b=False,a=False))
        mask=clamp(scale(red,3.8,-2160,14400),-1840,14400)
        fine=mix(a,b,mask,-1530,13500)
        cliff=mix(fine,large,node('Constant',-1440,14300,r=.32),-1170,13600)
        up=link(node('PixelNormalWS',-2800,15200),node('ComponentMask',-2440,15200,r=False,g=False,b=True,a=False))
        slope=link(up,node('OneMinus',-2120,15200))
        weight=op('Multiply',-1400,15100,A=height,B=clamp(scale(slope,4.,-1830,15200),-1570,15300))
        out(mix(color,cliff,weight,-740,13750),P.MP_BASE_COLOR)
        ed.recompile_material(mat)
    def geometric(tex=None):
        dx=link(pos,node('DDX',-4510,16100))
        dy=link(pos,node('DDY',-4510,16400))
        surface=link(op('CrossProduct',-4130,16100,A=dx,B=dy),node('Normalize',-3780,16100))
        # カメラに向く側を選び、急斜面での反転を防ぐ。
        dot=op('DotProduct',-3390,16400,A=surface,B=node('CameraVectorWS',-3770,16500))
        face=op('Multiply',-3030,16100,A=surface,B=link(dot,node('Sign',-3100,16400)))
        if tex:
            from ridge_normals import N,STEP,X0,Y0
            xy=link(pos,node('ComponentMask',-4470,17100,r=True,g=True,b=False,a=False))
            origin=node('Constant2Vector',-4460,17300,r=X0-.5*STEP,g=Y0-.5*STEP)
            uv=scale(op('Subtract',-4040,17100,A=xy,B=origin),1/(N*STEP),-3660,17100)
            face=link(uv,node('TextureSample',-3340,17100,texture=tex,sampler_type=u.MaterialSamplerType.SAMPLERTYPE_NORMAL),'UVs')
        def enum(cls,name):
            value,=[getattr(cls,k) for k in dir(cls) if k.replace('_','').lower()==name]
            return value
        tangent=link(face,node('Transform',-2670,16100,
            transform_source_type=enum(u.MaterialVectorCoordTransformSource,'transformsourceworld'),
            transform_type=enum(u.MaterialVectorCoordTransform,'transformtangent')))
        out(link(mix(normal,tangent,height,-1850,16100),node('Normalize',-1510,16100)),P.MP_NORMAL)
        ed.recompile_material(mat)
    return flatten,rock,geometric
