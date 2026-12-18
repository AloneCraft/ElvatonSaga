"""上流の急な岩壁を地形から抽出する。位置と高さはメートル。"""
import math
import random


def faces(height,anchor,axis):
    rng=random.Random(700341)
    ax,ay=anchor
    ux,uy=axis
    for row in range(-25,26):
        for col in range(-18,48):
            s=col*7.5+rng.uniform(-3.7,3.7)
            d=row*8.5+rng.uniform(-4.2,4.2)
            x,y=ax+s*ux-d*uy,ay+s*uy+d*ux
            z=height(x,y)
            if z<35 or abs(d)<13 or (s/380)**2+(d/210)**2>1:continue
            gx=(height(x+2,y)-height(x-2,y))*.25
            gy=(height(x,y+2)-height(x,y-2))*.25
            if math.hypot(gx,gy)<.72:continue
            ledge=.5+.5*math.sin(.13*d+.07*s+math.sin(.28*d))
            radius=min(rng.uniform(6,13)+ledge*5,abs(d)-9,(z-23)*.55)
            yaw=math.degrees(math.atan2(gy,gx))+rng.uniform(-32,32)+rng.choice((0,180))
            yield x,y,z,radius,yaw,rng.uniform(-40,40),rng.uniform(-62,62),.81+ledge*.53


def fall_ledges(height,points):
    rng = random.Random(617390)
    for start, end in zip(points, points[1:]):
        dx, dy = end['x'] - start['x'], end['y'] - start['y']
        length = math.hypot(dx, dy)
        ux, uy = dx / length, dy / length
        yaw = math.degrees(math.atan2(uy, ux))
        for step in range(4, int(length) - 2, 7):
            s = step + rng.uniform(-3.4, 3.4)
            # 崖の両側と既存の岩壁に重ね、露出する岩肌の幅を一定にしない。
            for flank in (-16, -6, 6, 16):
                offset = flank + rng.uniform(-4, 4) + 2.4 * math.sin(s * .13)
                x = start['x'] + s * ux - offset * uy
                y = start['y'] + s * uy + offset * ux
                z = height(x, y)
                if not 33 < z < 480 or abs(height(x + 2 * ux, y + 2 * uy) - z) < 2:
                    continue
                radius = rng.uniform(3.4, 8.5)
                if abs(offset) < 7:
                    radius *= .62
                yield (
                    x, y, z - .45, radius, yaw + rng.uniform(-52, 52),
                    rng.uniform(-48, 48), rng.uniform(-42, 42), rng.uniform(.64, 1.18),
                )


def apply(u,world,actors,lab,log,*,fall=False):
    from ground_chapter import read
    river,=[r for r in read(lab/'WorldData/W1/sketch.json')['rivers'] if r['id']=='RIV-001641']
    p,q,r=river['points']
    theta=math.atan2(q['y']-r['y'],q['x']-r['x'])
    v=u.Vector
    ignore=[o for o in actors if not isinstance(o,u.LandscapeProxy)]
    def height(x,y):
        hit=u.SystemLibrary.line_trace_single(world,v(x*100,y*100,60000),v(x*100,y*100,-5000),
            u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
        if not hit or not isinstance(hit.to_tuple()[9],u.LandscapeProxy):raise RuntimeError(('地形なし',x,y))
        return hit.to_tuple()[4].z/100
    label='Morning_FallLedges' if fall else 'Morning_UpperCrags'
    folder='EVS/美術/第01章/岸辺'
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    mesh=u.load_asset('/Game/Evs/Art/Quixel/SM_IcelandicBoulder')
    bounds=mesh.get_bounds()
    e=bounds.box_extent
    origin=bounds.origin
    batch=[]
    rocks = fall_ledges(height, (p,q,r)) if fall else faces(height,(q['x'],q['y']),(math.cos(theta),math.sin(theta)))
    for x,y,z,radius,yaw,pitch,roll,h in rocks:
        scale=v(64*radius/e.x,100*radius/e.y,100*radius*h/e.z)
        rot=u.Rotator(yaw=yaw,pitch=pitch,roll=roll)
        center=v(x*100,y*100,z*100)
        offset=u.MathLibrary.transform_location(u.Transform(v(0,0,0),rot,scale),origin)
        batch.append(u.Transform(center-offset,rot,scale))
    if not batch:raise RuntimeError('上流の斜面がありません')
    old=[o for o in actors if o.get_actor_label()==label]
    if len(old)>1 or any(str(o.get_folder_path())!=folder for o in old):raise RuntimeError(label)
    if old and not api.destroy_actor(old[0]):raise RuntimeError(label)
    actor=api.spawn_actor_from_class(u.Actor,v(q['x']*100,q['y']*100,2000))
    actor.set_actor_label(label)
    actor.set_folder_path(folder)
    actor.set_actor_enable_collision(False)
    ss=u.get_engine_subsystem(u.SubobjectDataSubsystem)
    root=ss.k2_gather_subobject_data_for_instance(actor)[0]
    handle,err=ss.add_new_subobject(u.AddNewSubobjectParams(parent_handle=root,new_class=u.HierarchicalInstancedStaticMeshComponent))
    comp=u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
    if not comp:raise RuntimeError(str(err))
    comp.set_static_mesh(mesh)
    comp.set_collision_profile_name('NoCollision')
    comp.add_instances(batch,False,True,False)
    if comp.get_instance_count()!=len(batch) or actor.get_actor_enable_collision():raise RuntimeError(label)
    log(label,len(batch))
