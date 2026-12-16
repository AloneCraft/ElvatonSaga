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
 S.render.film_transparent=True;S.render.filepath=P+'/'+name+'.png';pass
 o.hide_render=True;o.select_set(False);V.clear();F.clear();M.clear()
def wall(x,y,w,h,z=0,a=0):
 R=rot(a);n=max(1,round(h/.52));k=max(1,round(w/1.15))
 for j in range(n):
  for i in range(k+j%2):
   l=max(0,i-.5*(j%2));r=min(k,i+1-.5*(j%2))
   box(Vector((x,y,z))+R@Vector((random.uniform(-.025,0),w*((l+r)/2/k-.5),h*(j+.5)/n)),(.98,w*(r-l)/k-.016,h/n-.018),random.choice([0,0,0,1,2]),R)
box((-4,0,1.2),(15.8,29.8,2.4),2)
wall(-11.48,0,30,10)
for s in [-1,1]:
 if s==1:wall(-4,s*14.48,16,10,0,pi/2)
 else:
  wall(-10.5,-14.48,3,10,0,pi/2)
  wall(-.5,-14.48,9,10,0,pi/2)
  wall(-7,-14.48,4,3.6,6.4,pi/2)
  box((-7,-14.97,6.65),(4.8,.26,.5),1)
  for x in [-9.2,-4.8]:
   for i in range(8):box((x,-14.98,2.65+i*.5),(.39,.24,.49),1)
 wall(3.51,s*8.75,12.5,10)
 box((0.57,s*11.5,11.97),(4.88,4.92,2.02),2)
 wall(1,s*14.48,6,3,10,pi/2)
 wall(3.51,s*12,6,3,10)
 for z in [3.25,8.4,12.55]:
  box((1.05,s*11.92,z),(6.26,6.13,.3),3)
 for dx in [-2.5,-.84,.84,2.5]:
  for dy in [-2.5,2.5]:
   box((1+dx,s*12+dy,13.5),(1,1,1),0)
   if abs(dx)<1:box((1+dy,s*12+dx,13.5),(1,1,1),0)
 for z in [5.7,10.55]:
  for y in [-1.25,1.25]:
   box((4.03,s*12+y,z),(.075,.35,1.63),6)
   for t in [-1,1]:box((4.1,s*12+y,z+t*.86),(.21,.8,.15),1)
 box((4.12,s*4.27,6.45),(.1,1.4,4.45),11)
 box((4.2,s*4.27,6.65),(.1,.78,.78),12,rot(pi/4,'X'))
 box((4.19,s*4.27,8.73),(.18,1.82,.15),5)
 for j in range(8):
  h=.3*(j+1);box((11.5-j,s*5.5,(h+.8)/2),(1,1,h+.8),2)
  box((11.5-j,s*5.5,h+.75),(.998,1.06,.12),0)
 for i in range(9):box((4.12,s*2.76,2.4+(i+.5)*5/9),(.5,.52,.54),1)
for j in range(8):
 for i in range(8):box((11.5-j,(i-3.5)*1.25,.15*(j+1)),(1,1.247,.3*(j+1)),random.choice([0,1,2]))
wall(3.51,0,5,2.6,7.4)
box((4.16,0,7.68),(.59,6.4,.56),1)
box((-4,0,10.5),(16,30,1),3)
for i in range(-5,6):box((3.5,1.65*i,11.5),(1,1,1),0)
for s in [-1,1]:
 for i in range(5):box((-11.5+2*i,s*14.5,11.5),(1,1,1),0)
for j in range(22):
 h=min(2.4,(j+.5)*2.4/17)
 for k in range(4):
  box((11.5-j,-15.5-k,h*.5),(.999,.997,h),random.choice([0,1,2]))
finish('MorningCastleCargo',(5,-4,2))
b.ops.wm.save_as_mainfile(filepath=P+'/CastleCargo.blend')
