def town():
 stone,road,deck,timber=[u.load_asset(dest+'M_'+k) for k in ('VillageStone','Paving','OakDeck','VillageBeam')]
 assert all([stone,road,deck,timber])
 roof=u.load_asset(dest+'MorningGable')
 assert roof
 n=collections.Counter()
 for o in actors:
  label=o.get_actor_label()
  if label.startswith('MorningGable_') and str(o.get_folder_path())=='EVS/美術/第01章/家並み':assert a.destroy_actor(o)
 for o in actors:
  if not u.SystemLibrary.is_valid(o):continue
  label=o.get_actor_label()
  loc=o.get_actor_location()
  house=label.startswith('EVS_Building_') and o!=castle and -111000<loc.x<-94000 and -290000<loc.y<-274000
  street=label.startswith(('EVS_Street_TWN-000801_','EVS_Plaza_TWN-000801_'))
  bridge=label.startswith('EVS_Bridge_TWN-000801_')
  if not (house or street or bridge):continue
  for c in o.get_components_by_class(u.DynamicMeshComponent):
   c.modify();c.set_material(0,stone if house else deck if bridge else road)
   if house:c.set_material(1,timber)
   n['walls' if house else 'bridge' if bridge else 'roads']+=1
  if house:
   b,h=o.get_actor_bounds(False)
   angle=math.radians(o.get_actor_rotation().yaw)
   x,y=abs(math.cos(angle)),abs(math.sin(angle))
   if abs(x-y)<.0001:w,d=10,8
   else:d,w=[round(k*2/100,2) for k in ((x*h.x-y*h.y)/(x*x-y*y),(x*h.y-y*h.x)/(x*x-y*y))]
   log('house',label,d,w,h.z/50)
   assert 3<=d<=30 and 3<=w<=30
   obj=a.spawn_actor_from_class(u.StaticMeshActor,loc,o.get_actor_rotation())
   obj.set_actor_label('MorningGable_'+label);obj.set_folder_path('EVS/美術/第01章/家並み')
   c=obj.static_mesh_component;c.set_static_mesh(roof);c.set_collision_profile_name('NoCollision');obj.set_actor_enable_collision(False)
   obj.set_actor_scale3d(V(d/8,w/8,h.z/200))
   for i,s in enumerate(roof.static_materials):
    k=str(s.get_editor_property('material_slot_name'))
    c.set_material(i,u.load_asset(dest+'M_Chapter_'+k))
   n['gables']+=1
 log('town',n)
 assert n['walls'] and n['roads'] and n['gables']==n['walls']

def banks():
 # 川の外縁の草むらだけを追加する。既存のPCGの点と衝突は保持する。
 for o in a.get_all_level_actors():
  if o.get_actor_label()=='Morning_Banks01' and str(o.get_folder_path())=='EVS/美術/第01章/岸辺':assert a.destroy_actor(o)
 river=next(r for r in json.load(open(p+'/WorldData/W1/sketch.json',encoding='utf-8-sig'))['rivers'] if r['id']=='RIV-001642')
 pts=[(q['x'],q['y']) for q in river['points'][:3]]
 rng=random.Random(8001)
 groups=collections.defaultdict(list)
 for (x,y),(X,Y) in zip(pts,pts[1:]):
  l=math.hypot(X-x,Y-y);dx,dy=(X-x)/l,(Y-y)/l
  for j in range(round(l/2)):
   d=rng.uniform(0,l);off=rng.choice([-1,1])*(river['widthM']/2+rng.uniform(.6,3.1))
   cx,cy=x+d*dx-off*dy,y+d*dy+off*dx
   if cy>-2856 or cx>-806:continue
   for i in range(rng.randint(4,12)):
    t=rng.uniform(-1.8,1.8);b=rng.uniform(-.7,.7)
    xx,yy=cx+t*dx-b*dy,cy+t*dy+b*dx
    z=ground(xx,yy)
    if not 10<z<25:continue
    shrub=i==0 and j%3==1
    scale=rng.uniform(.38,.72) if shrub else rng.uniform(.7,1.5)
    groups['Elderberry_02' if shrub else 'KikuyuGrass_01'].append(u.Transform(v(xx,yy,z-.025),u.Rotator(yaw=rng.uniform(-180,180)),V(scale,scale,scale)))
 obj=a.spawn_actor_from_class(u.Actor,v(-910,-2980,18))
 obj.set_actor_label('Morning_Banks01');obj.set_folder_path('EVS/美術/第01章/岸辺');obj.set_actor_enable_collision(False)
 for k,ts in groups.items():
  c=attach(obj);c.set_static_mesh(u.load_asset(D+'Plants/SM_'+k));c.set_collision_profile_name('NoCollision')
  c.add_instances(ts,False,True,False)
  log('banks',k,c.get_instance_count())
 obj.modify()
