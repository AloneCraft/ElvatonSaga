from math import sin,cos,pi,hypot,radians,atan2,degrees
from random import Random
from collections import defaultdict


class Fan:
    """崩落中心からの扇状の土砂。起伏はcm、外周は元の地形に沈める。"""
    def __init__(self,frame,radius):
        self.x,self.y=frame['position_m'][:2]
        self.radius=radius
        self.n=self.m=160
        self.step=radius*2/self.n
        self.c,self.s=1.,0.
        self.values=[self.offset((i-80)*self.step,(j-80)*self.step) for j in range(161) for i in range(161)]

    def xy(self,x,y):
        return self.x+x,self.y+y

    def offset(self,x,y):
        t=hypot(x,y)/self.radius
        lane=.71*x+.7*y+1.3*sin(.32*x+.22*y)
        v=5+2.2*sin(2.3*lane+.5*y)+2.6*cos(1.83*x-.62*y)+1.1*sin(4*y)
        return -22+min(1,max(0,(.96-t+.032*sin(x-.4*y))*8))*(v+22)


def debris(fan,wheel,seed,clear=()):
    rng=Random(seed)
    for i in range(195):
        angle=rng.uniform(-pi,pi)
        distance=fan.radius*rng.random()**.65
        cx,cy=cos(angle)*distance,sin(angle)*distance
        cluster=rng.uniform(.7,2.8)
        for j in range(46):
            a,b=rng.gauss(0,cluster),rng.gauss(0,cluster*.53)
            x,y=cx+.71*a+.7*b,cy-.7*a+.71*b
            if j==0 and i%7==0:
                kind='FallenFirTree' if i%2 else 'MossyLog'
                radius=rng.uniform(1.4,3.7)
            elif j<3:
                kind='IcelandicBoulder'
                radius=rng.uniform(.48,2.6)*(1.25-.52*distance/fan.radius)
            else:
                radius=.045+.52*rng.random()**3.45
                kind='HovsBeachRock' if radius>.26 else 'EvsWaterworn_v2_'+str(rng.randrange(3))
            yaw=rng.uniform(-81,-9) if 'Log' in kind or 'Tree' in kind else rng.uniform(-180,180)
            px,py=fan.xy(x,y)
            if hypot(x,y)+1.8*radius>=fan.radius-.8 or hypot(px-wheel[0],py-wheel[1])<4+1.8*radius:continue
            if any(hypot(px-x0,py-y0)<margin+1.8*radius for x0,y0,margin in clear):continue
            yield kind,px,py,radius,yaw


def apply(u,world,actors,lab,registry,log):
    from ground_chapter import read,clearances
    from river_relief import relief
    modules=read(registry/'modules.json')
    frames=read(registry/'W1.json')['frames']
    spec,=[s for s in read(lab/'WorldData/W1/sketch.json')['landslides'] if s['id']==modules['Slide']['reference']]
    if [spec['center'][k] for k in ('x','y')]!=frames['Slide']['position_m'][:2] or spec['radiusM']!=modules['Slide']['layout']['radius_m']:
        raise RuntimeError('山崩れの登録位置・半径の再確認が必要です')
    fan=Fan(frames['Slide'],spec['radiusM'])
    wheel=frames['Wheel']['position_m']
    v=u.Vector
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    folder='EVS/美術/第01章/岸辺'
    label='Morning_SlideDebris'
    old=[o for o in actors if o.get_actor_label()==label]
    if len(old)>1 or any(str(o.get_folder_path())!=folder for o in old):raise RuntimeError(label)
    if old and not api.destroy_actor(old[0]):raise RuntimeError(label)
    ignore=[o for o in actors if o not in old and not isinstance(o,u.LandscapeProxy)]
    def floor(x,y):
        hit=u.SystemLibrary.line_trace_single(world,v(x*100,y*100,9000),v(x*100,y*100,-5000),
            u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
        if not hit or not isinstance(hit.to_tuple()[9],u.LandscapeProxy):raise RuntimeError(('山崩れの地形なし',x,y))
        return hit.to_tuple()[4]
    actor=api.spawn_actor_from_class(u.Actor,v(fan.x*100,fan.y*100,2000))
    actor.set_actor_label(label)
    actor.set_folder_path(folder)
    actor.set_actor_enable_collision(False)
    mat=u.load_asset('/Game/Evs/Art/Ground/M_RiverStudy_3a187bf8d7ad')
    if not mat:raise RuntimeError('土砂の材質がありません')
    sections,triangles=relief(u,actor,floor,mat,fan)
    if sections!=1:raise RuntimeError('土砂生成失敗')
    batches=defaultdict(list)
    meshes={}
    rng=Random(531)
    _,points=clearances(registry)
    local=[p for p in points if hypot(p[0]-fan.x,p[1]-fan.y)<fan.radius+p[2]]
    for key,x,y,r,yaw in debris(fan,wheel,1643,local):
        p=floor(x,y)
        if p.z<100*wheel[2]-20:continue
        if key not in meshes:
            name='SM_'+key
            path='Ground/Sediment/'+name+'/StaticMeshes/' if key.startswith('Evs') else 'Quixel/'
            mesh=u.load_asset('/Game/Evs/Art/'+path+name)
            meshes[key]=mesh,mesh.get_bounds()
        mesh,bounds=meshes[key]
        e=bounds.box_extent
        factor=100*r/max(e.x,e.y,e.z)
        timber=key in ('FallenFirTree','MossyLog')
        if timber:
            a=radians(yaw)
            dx,dy=cos(a)*r*.84,sin(a)*r*.84
            pitch=degrees(atan2(floor(x+dx,y+dy).z-floor(x-dx,y-dy).z,168*r))
            roll=rng.uniform(-12,12)
        else:
            pitch,roll=rng.uniform(-23,23),rng.uniform(-32,32)
        scale=v(factor,factor*.92,factor*rng.uniform(.68,1.1))
        rot=u.Rotator(yaw=yaw,pitch=pitch,roll=roll)
        off=u.MathLibrary.transform_location(u.Transform(v(0,0,0),rot,scale),bounds.origin)
        p.z+=max(0,fan.offset(x-fan.x,y-fan.y))+scale.z*e.z*(.39 if timber else .08)
        batches[key].append(u.Transform(p-off,rot,scale))
    ss=u.get_engine_subsystem(u.SubobjectDataSubsystem)
    for key,items in batches.items():
        root=ss.k2_gather_subobject_data_for_instance(actor)[0]
        handle,err=ss.add_new_subobject(u.AddNewSubobjectParams(parent_handle=root,new_class=u.HierarchicalInstancedStaticMeshComponent))
        comp=u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
        if not comp:raise RuntimeError(str(err))
        comp.set_static_mesh(meshes[key][0])
        comp.set_collision_profile_name('NoCollision')
        comp.add_instances(items,False,True,False)
        if len(items)!=comp.get_instance_count():raise RuntimeError(key)
    if not batches or actor.get_actor_enable_collision():raise RuntimeError(label)
    log('山崩れ',triangles,{k:len(v) for k,v in batches.items()})
