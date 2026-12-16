import bpy as b, bmesh, random, math, os
from mathutils import Vector,Matrix
from math import sin,cos,pi
P=os.path.dirname(__file__)
S=b.context.scene
b.ops.wm.read_factory_settings(use_empty=True)
S=b.context.scene
random.seed(81)
mats=[]
for name,h in zip('Lime Sand Ash Slate Oak Cedar Pitch Iron Crimson Straw Reed Blue Gold'.split(),'b5a68e c4b59c 998e81 515461 885536 a87846 463329 31343a b22e22 d8ae67 b48347 244861 e5ad54'.split()):
 m=b.data.materials.new(name);m.diffuse_color=tuple((int(h[i:i+2],16)/255)**2.2 for i in (0,2,4))+(1,);m.roughness=.8;mats.append(m)
def rot(a,axis='Z'):return Matrix.Rotation(a,3,axis)
V=[];F=[];M=[]
def solid(p,m):
 n=len(V);V.extend(p)
 for face in [(3,2,1,0),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)]:
  F.append([n+i for i in face]);M.append(m)
def box(c,d,m,R=Matrix.Identity(3)):
 solid([Vector(c)+R@Vector((x*d[0]/2,y*d[1]/2,z*d[2]/2)) for z in [-1,1] for x,y in [(-1,-1),(1,-1),(1,1),(-1,1)]],m)
def ring(c,r,w,h,m,R=Matrix.Identity(3),N=32):
 for i in range(N):
  solid([Vector(c)+R@Vector((u*cos(a),u*sin(a),z)) for z in [-h/2,h/2] for u,a in [(r-w,2*pi*i/N),(r,2*pi*i/N),(r,2*pi*(i+1)/N),(r-w,2*pi*(i+1)/N)]],m)
  for idx in [-2,-3]:
   del F[idx];del M[idx]
def wheel(c,m,R=Matrix.Identity(3)):
 for r,w,h,k in [(.61,.085,.115,m),(.625,.015,.12,7),(.133,.131,.226,m),(.139,.006,.162,7),(.069,.068,.24,5)]:ring(c,r,w,h,k,R)
 for i in range(6):box(c,(1.09,.045,.055),m,R@rot(pi*i/6))
def finish(name,view):
 mesh=b.data.meshes.new(name);mesh.from_pydata(V,[],F)
 for m in mats:mesh.materials.append(m)
 mesh.polygons.foreach_set('material_index',M)
 bm=bmesh.new();bm.from_mesh(mesh);bmesh.ops.remove_doubles(bm,verts=list(bm.verts),dist=.00001);bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces));bm.to_mesh(mesh);bm.free()
 o=b.data.objects.new(name,mesh);S.collection.objects.link(o);b.context.view_layer.objects.active=o;o.select_set(True)
 b.ops.object.mode_set(mode='EDIT');b.ops.mesh.select_all(action='SELECT');b.ops.uv.cube_project(cube_size=2);b.ops.object.mode_set(mode='OBJECT')
 b.context.view_layer.update()
 print('RESULT',name,tuple(round(i,4) for i in o.dimensions),len(mesh.polygons)*2,flush=True)
 b.ops.export_scene.fbx(filepath=P+'/'+name+'.fbx',use_selection=True,add_leaf_bones=False,axis_forward='-Y',axis_up='Z',bake_anim=False)
 cam=b.data.cameras.new('Lens');cam.type='ORTHO';C=b.data.objects.new('View',cam);S.collection.objects.link(C);S.camera=C
 mid=sum((Vector(p) for p in o.bound_box),Vector())/8
 C.location=mid+Vector(view).normalized()*65;C.rotation_euler=(mid-C.location).to_track_quat('-Z','Y').to_euler()
 pts=[C.rotation_euler.to_matrix().transposed()@(Vector(v)-mid) for v in V]
 cam.ortho_scale=max(max(abs(p.x),abs(p.y)*1.5) for p in pts)*2.17
 S.render.engine='BLENDER_WORKBENCH';S.render.resolution_x=1080;S.render.resolution_y=720;S.render.resolution_percentage=100
 sh=S.display.shading;sh.color_type='MATERIAL';sh.show_cavity=True;sh.cavity_type='BOTH';sh.show_shadows=True;sh.show_specular_highlight=False
 S.render.film_transparent=True;S.render.filepath=P+'/'+name+'.png';b.ops.render.render(write_still=True)
 o.hide_render=True;o.select_set(False);V.clear();F.clear();M.clear()
wheel((0,0,0),8)
finish('MorningWheel',(1,-2,2))
for s in [-1,1]:
 wheel((0,s*.88,.625),4,rot(pi/2,'X'))
 box((.64,s*.49,.66),(3.72,.09,.11),4,rot(.085,'Y'))
 for i in range(3):box((0,s*.72,.9+i*.144),(2.16,.065,.132),4+i%2)
 for x in [-.96,0,.96]:box((x,s*.77,1),(.084,.065,.59),6)
 for i in range(2):box((s*1.05,0,.9+i*.145),(.06,1.4,.13),5)
box((0,0,.625),(.12,2.06,.12),6)
for j in range(9):box((0,(j-4)*.16,.786),(2.16,.155,.08),4+j%2)
for x,y,z in [(x,y,.83) for x in [-.65,0,.65] for y in [-.34,.34]]+[(-.32,0,1.31),(.32,0,1.31)]:
 ring((x,y,z+.02),.22,.219,.035,6,N=20)
 for i in range(12):ring((x,y,z+.02+i*.04),.223+.007*i,.027,.038,9+i%2,N=20)
 for i in range(10):
  a=i*pi/5;box((x+.25*cos(a),y+.25*sin(a),z+.24),(.025,.03,.49),10,rot(a)@rot(.14,'Y'))
 ring((x,y,z+.48),.31,.045,.038,9,N=24)
finish('MorningCart',(3,-5,2.8))
def hull(x,t):return (1.35+.25*t)*(1-.46*(x/4)**4)
def rise(x):return .38*(x/4)**4
for j in range(20):
 x=-4+.4*j
 solid([(u,s*hull(u,0),rise(u)+z) for z in [0,.12] for u,s in [(x,-1),(x+.4,-1),(x+.4,1),(x,1)]],4+j%2)
 for s in [-1,1]:
  for i in range(6):
   solid([(u,s*(hull(u,t)-d),rise(u)+t*.9) for t in [i/6,(i+.98)/6] for u,d in [(x,0),(x+.4,0),(x+.4,.09),(x,.09)]],6 if i==5 else 4+i%2)
  if j%3==1:box((x,s*(hull(x,.5)-.12),rise(x)+.5),(.1,.1,.84),6,rot(-s*.26,'X'))
for s in [-1,1]:
 for i in range(5):box((s*3.97,0,.47+.18*i),(.09,2*hull(4,i/5),.175),4+i%2)
 box((s*2.7,0,.72),(.42,2.76,.1),5)
 for y in [-1,1]:box((s*2.7,y*1.28,.76),(.14,.14,1.2),6)
finish('MorningFerry',(3,-5,3))
