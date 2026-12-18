"""川筋方向と横断方向の距離（m）から砂の堆積高（cm）を求める。"""
from math import sin,cos,sqrt,floor
from functools import lru_cache


def deposit(s,d):
    edge=min(12-abs(s),6-abs(d))
    if edge<=0:return -.8
    lane=d+.37*sin(s*1.52)+.13*cos(3.3*s-.88*d)
    bar=.5+.5*sin(3.8*lane+.83*cos(2*d+s))
    wave=sin(14*s+4*d+2.3*sin(3*d-.73*s)+.72*cos(s*4.5+d))
    fleck=sin(32*s-11*d)*cos(24*d+7*s)+.67*sin(41*d+14*s)*cos(28*s)
    h=.87+3.85*bar**2+.69*wave+.36*fleck+.42*cos(lane*11+3*s)
    t=min(1,edge/1.2)
    return -.8+(h+.8)*t*t*(3-2*t)


@lru_cache(maxsize=181000)
def sample(i,j):
    return deposit(i*.04,j*.04)


def contact(s,d):
    # 砂の三角形と同じ対角線で補間し、粒の中心を描画面に合わせる。
    if abs(s)>=12 or abs(d)>=6:return 0.
    x,y=s*25,d*25
    i,j=floor(x),floor(y)
    a,b=x-i,y-j
    if a+b<=1:
        h=sample(i,j)*(1-a-b)+sample(i+1,j)*a+sample(i,j+1)*b
    else:
        h=sample(i+1,j+1)*(a+b-1)+sample(i+1,j)*(1-b)+sample(i,j+1)*(1-a)
    return max(0.,h)


def sediment_ridges(s, d):
    """川筋に沿う小さな砂の堆積と、砂が薄い場所の高低差をcmで返す。"""
    lane = d + .28*sin(.77*s) + .11*sin(2.1*s + .5*d)
    ridges = (.5 + .5*sin(6.2*lane + .48*s))**4
    pockets = (.5 + .5*sin(1.5*s - 2.6*d))**2
    ripple = sin(2.7*s + 6.5*d + .85*cos(s))
    edge = min(1., max(0., (12-abs(s))/1.8), max(0., (6-abs(d))/1.25))
    return (3.2*ridges*pockets + .55*ripple)*edge*edge*(3-2*edge)


def shore_opacity(along, across, along_half_width, across_half_width):
    """砂州の外周約1mで、地面と重なる面を徐々に薄くする。"""
    longitudinal = along_half_width - abs(along)
    transverse = across_half_width - abs(across)
    width = 1.05 + .23*sin(1.82*along + .8*sin(across)) + .13*cos(2.9*across - .42*along)
    t = min(1., max(0., min(longitudinal, transverse) / width))
    return t*t*(3-2*t)


class PaintedBar:
    """重みの境界で沈む砂州。描画する三角形の高さを小石の接地にも使う。"""
    def __init__(self,frame,geo,layers,n=300,m=150,step=.08,*,ridges=False):
        from math import radians
        angle=radians(frame['yaw_deg'])
        self.c,self.s=cos(angle),sin(angle)
        self.x,self.y=frame['position_m'][:2]
        self.n,self.m,self.step=n,m,step
        w,h=geo['size']
        ox,oy=geo['origin']
        self.values=[]
        for j in range(m+1):
            for i in range(n+1):
                a,b=(i-n/2)*step,(j-m/2)*step
                x,y=self.xy(a,b)
                fx,fy=(x-ox)/geo['spacing'],(y-oy)/geo['spacing']
                col,row=floor(fx),floor(fy)
                if not (0<=col<w-1 and 0<=row<h-1):raise ValueError((x,y))
                k=row*w+col
                tx,ty=fx-col,fy-row
                def weight(data):
                    return ((1-ty)*((1-tx)*data[k]+tx*data[k+1])+ty*((1-tx)*data[k+w]+tx*data[k+w+1]))/255
                strength=min(1,max(0,(weight(layers['Riverbed'])-.4)*2.5))*(1-weight(layers['Trail']))
                fade=min(1,min(i,n-i,j,m-j)*step/.75)
                height = deposit(a,b)
                if ridges:
                    height += sediment_ridges(a,b)
                self.values.append(-.8+(height+.8)*strength*fade)

    def xy(self,a,b):
        return self.x+a*self.c-b*self.s,self.y+a*self.s+b*self.c

    def height(self,x,y):
        a,b=x-self.x,y-self.y
        fx=(a*self.c+b*self.s)/self.step+self.n/2
        fy=(b*self.c-a*self.s)/self.step+self.m/2
        if not (0<=fx<self.n and 0<=fy<self.m):return 0.
        i,j=floor(fx),floor(fy)
        a,b=fx-i,fy-j
        w=self.n+1
        k=j*w+i
        v=self.values
        if a+b<=1:return max(0.,v[k]*(1-a-b)+v[k+1]*a+v[k+w]*b)
        return max(0.,v[k+w+1]*(a+b-1)+v[k+1]*(1-b)+v[k+w]*(1-a))


def relief(u,actor,pt,mat,bar=None,*,component=None,feathered=False):
    comp=component
    if comp is None:
        ss=u.get_engine_subsystem(u.SubobjectDataSubsystem)
        root=ss.k2_gather_subobject_data_for_instance(actor)[0]
        par=u.AddNewSubobjectParams(parent_handle=root,new_class=u.ProceduralMeshComponent)
        handle,err=ss.add_new_subobject(par)
        comp=u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
        if not comp:raise RuntimeError(str(err))
    comp.set_collision_profile_name('NoCollision')
    comp.set_world_transform(u.Transform(u.Vector(),u.Rotator(),u.Vector(1,1,1)),False,True)
    # 高さは既存の地面から採る。外周は地中に沈める。
    n,m,step,axis,s=(bar.n,bar.m,bar.step,bar.c,bar.s) if bar else (600,300,.04,.7508,-.6605)
    vertices=[]
    uv=[]
    triangles=[]
    normals=[]
    colors=[]
    for j in range(m+1):
        d=(j-m/2)*step
        for i in range(n+1):
            along=(i-n/2)*step
            p=pt(*bar.xy(along,d)) if bar else pt(along,d)
            p.z+=bar.values[j*(n+1)+i] if bar else sample(i-n//2,j-m//2)
            vertices.append(p)
            uv.append(u.Vector2D(p.x*.01,p.y*.01))
            if feathered:
                alpha=shore_opacity(along,d,n*step/2,m*step/2)
                colors.append(u.LinearColor(1,1,1,alpha))
            if i<n and j<m:
                k=j*(n+1)+i
                triangles.extend((k,k+n+1,k+1,k+1,k+n+1,k+n+2))
    for k,p in enumerate(vertices):
        i,j=k%(n+1),k//(n+1)
        a=vertices[k+(i<n)]
        b=vertices[k-(i>0)]
        c=vertices[k+(n+1)*(j<m)]
        e=vertices[k-(n+1)*(j>0)]
        ds=(a.z-b.z)/(step*100*(2 if 0<i<n else 1))
        dd=(c.z-e.z)/(step*100*(2 if 0<j<m else 1))
        z=1/sqrt(1+ds*ds+dd*dd)
        normals.append(u.Vector(-z*(axis*ds-s*dd),-z*(s*ds+axis*dd),z))
    comp.create_mesh_section_linear_color(0,vertices,triangles,normals,uv,[],[],[],colors,[],False,False)
    comp.set_material(0,mat)
    return comp.get_num_sections(),len(triangles)//3
