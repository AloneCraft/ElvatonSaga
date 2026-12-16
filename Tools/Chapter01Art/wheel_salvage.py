"""荷車の車輪を分割し、山崩れで折れたスポークと外周の継ぎ目を作る。単位はcm。"""
from math import cos,sin,tau
from random import Random

def parts():
    rng=Random(713)
    buffers={k:([],[]) for k in ('Crimson','Cedar','Iron')}
    def sweep(slot,loops,closed=False):
        v,t=buffers[slot]
        start=len(v)
        n=len(loops[0])
        for row in loops:v.extend(row)
        for i in range(len(loops) if closed else len(loops)-1):
            a=start+i*n
            b=start+((i+1)%len(loops))*n
            for j in range(n):
                h=(j+1)%n
                t.extend([(a+j,a+h,b+h),(a+j,b+h,b+j)])
        if not closed:
            end=start+(len(loops)-1)*n
            for j in range(1,n-1):
                t.extend([(start,start+j+1,start+j),(end,end+j,end+j+1)])
    def ring(slot,r,w,h,a=0,b=tau,steps=96,x=0,y=0,z=0):
        # 径方向と高さ方向の面取り
        k=min(.58,w*.28,h*.22)
        l=r-w
        d=h/2
        profile=[(l+k,-d),(r-k,-d),(r,-d+k),(r,d-k),(r-k,d),(l+k,d),(l,d-k),(l,-d+k)]
        rows=[]
        for j in range(steps+int(b-a<tau)):
            u=a+(b-a)*j/steps
            delta=.12*sin(7*u)+.08*sin(13*u) if r>50 else 0.
            rows.append([(x+(q+delta)*cos(u),y+(q+delta)*sin(u),z+f+delta*.65) for q,f in profile])
        sweep(slot,rows,b-a==tau)
    for i in range(8):
        ring('Crimson',61,8.5,11.5+rng.uniform(-.38,.38),i*tau/8+.002,(i+1)*tau/8-.002,16)
    ring('Iron',62.5,1.5,12,steps=128)
    ring('Crimson',13.3,10,22.6)
    ring('Iron',13.9,.7,16.2)
    ring('Cedar',6.9,5.3,24)
    for i in range(12):
        u=tau*i/12+rng.uniform(-.012,.012)
        c,s=cos(u),sin(u)
        def spoke(slot,rows):
            sections=[]
            for r,w,h,split in rows:
                outline=[(-w+.48,-h),(w-.48,-h),(w,-h+.48),(w,h-.48),(w-.48,h),(-w+.48,h),(-w,h-.48),(-w,-h+.48)]
                sections.append([((r+split[j])*c-q*s,(r+split[j])*s+q*c,z) for j,(q,z) in enumerate(outline)])
            sweep(slot,[list(reversed(row)) for row in sections])
        zero=[0]*8
        root=[(12.,3.45,3.55,zero),(17.,3.15,3.3,zero),(23.,2.56,2.85,zero)]
        tip=(54.,2.3,2.6,zero)
        if i==5:
            cut=[0,3,1,4,0,-3,2,-1]
            spoke('Crimson',root+[(31,2.35,2.7,cut)])
            spoke('Cedar',[(30.8,2.35,2.7,cut),(32,2.27,2.6,cut)])
            spoke('Crimson',[(48,2.22,2.55,cut),tip])
        else:spoke('Crimson',root+[(43,2.12,2.47,zero),tip])
        ring('Iron',.86,.77,.69,steps=10,x=56.8*c,y=56.8*s,z=5.91)
    return buffers

def replace(u,actors,log,persist=False):
    wheel,=[a for a in actors if a.get_actor_label()=='Morning_Wheel']
    source=wheel.static_mesh_component
    mats={str(k):source.get_material(i) for i,k in enumerate(source.get_material_slot_names())}
    api=u.get_editor_subsystem(u.EditorActorSubsystem)
    obj=api.spawn_actor_from_class(u.DynamicMeshActor,wheel.get_actor_location(),u.Rotator(roll=7,pitch=-4,yaw=19),transient=not persist)
    if persist:
        obj.set_actor_label('Morning_WheelBroken')
        obj.set_folder_path(wheel.get_folder_path())
        source.modify()
        source.set_hidden_in_game(True)
    obj.set_actor_enable_collision(False)
    comp,=obj.get_components_by_class(u.DynamicMeshComponent)
    comp.set_collision_profile_name('NoCollision')
    geo=comp.get_dynamic_mesh()
    total=0
    for i,(key,(vertices,triangles)) in enumerate(parts().items()):
        data=u.GeometryScriptSimpleMeshBuffers()
        data.set_editor_property('vertices',[u.Vector(*v) for v in vertices])
        data.set_editor_property('triangles',[u.IntVector(*t) for t in triangles])
        u.GeometryScript_MeshEdits.append_buffers_to_mesh(geo,data,material_id=i)
        comp.set_material(i,mats[key])
        total+=len(triangles)
    u.GeometryScript_Normals.set_per_face_normals(geo)
    log('車輪の三角形',total,'中心',str(obj.get_actor_location()))
    source.set_visibility(False)
    return obj
