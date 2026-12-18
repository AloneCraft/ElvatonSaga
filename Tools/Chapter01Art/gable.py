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
def union_gable_boxes():
 # 梁・窓枠・妻板・屋根板の重なりをソリッドの和にし、同じ平面の重複面と内部の面を除く。
 assert len(V)%8==0 and len(F)==len(M)==len(V)//8*6
 collection=b.data.collections.new('GableParts')
 S.collection.children.link(collection)
 parts=[]
 for index in range(0,len(V),8):
  face=index//8*6
  mesh=b.data.meshes.new('GablePart')
  mesh.from_pydata(V[index:index+8],[],[[v-index for v in f] for f in F[face:face+6]])
  for m in mats:mesh.materials.append(m)
  mesh.polygons.foreach_set('material_index',M[face:face+6])
  part=b.data.objects.new('GablePart',mesh)
  collection.objects.link(part)
  parts.append(part)
 base=parts.pop(0)
 collection.objects.unlink(base)
 S.collection.objects.link(base)
 b.context.view_layer.objects.active=base
 modifier=base.modifiers.new('JoinOverlappingParts','BOOLEAN')
 modifier.operation='UNION'
 modifier.solver='EXACT'
 modifier.operand_type='COLLECTION'
 modifier.collection=collection
 b.ops.object.modifier_apply(modifier=modifier.name)
 mesh=base.data
 assert mesh.polygons and len(mesh.materials)==len(mats)
 # 和を計算したときの分割線は、材質と面の向きが同じ場所だけ取り除く。
 bm=bmesh.new()
 bm.from_mesh(mesh)
 bmesh.ops.dissolve_limit(bm,angle_limit=.0001,verts=list(bm.verts),edges=list(bm.edges),delimit={'MATERIAL','NORMAL'})
 bm.to_mesh(mesh)
 bm.free()
 V[:]=[v.co.copy() for v in mesh.vertices]
 F[:]=[list(poly.vertices) for poly in mesh.polygons]
 M[:]=[poly.material_index for poly in mesh.polygons]
 for obj in [base]+parts:
  data=obj.data
  b.data.objects.remove(obj,do_unlink=True)
  if not data.users:b.data.meshes.remove(data)
 b.data.collections.remove(collection)

def finish(name,view):
 mesh=b.data.meshes.new(name);mesh.from_pydata(V,[],F)
 for m in mats:mesh.materials.append(m)
 mesh.polygons.foreach_set('material_index',M)
 bm=bmesh.new();bm.from_mesh(mesh);bmesh.ops.remove_doubles(bm,verts=list(bm.verts),dist=.00001);bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces));bm.to_mesh(mesh);bm.free()
 o=b.data.objects.new(name,mesh);S.collection.objects.link(o);b.context.view_layer.objects.active=o;o.select_set(True)
 b.ops.object.mode_set(mode='EDIT');b.ops.mesh.select_all(action='SELECT');b.ops.uv.cube_project(cube_size=2);b.ops.object.mode_set(mode='OBJECT')
 b.context.view_layer.update()
 mesh.calc_loop_triangles()
 print('RESULT',name,tuple(round(i,4) for i in o.dimensions),len(mesh.loop_triangles),flush=True)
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
# 8m四方、高さ4mの原寸を基準とする。既存建物の開口を塞がない。
for s in [-1,1]:
 for x in [-3.94,3.94]:
  box((x,s*3.94,2),(.27,.27,4),4)
 for z in [.32,3.72]:
  box((0,4*s,z),(8.2,.15,.18),5)
  if z>3:box((4*s,0,z),(.15,8.2,.18),5)
 for x in [-2.45,0,2.45]:
  box((x,s*4,2),(.15,.16,3.7),4)
  if x!=0:
   box((x,s*4.09,2.28),(1.26,.06,1.49),6)
   for k in [-1,0,1]:
    box((x+k*.61,s*4.14,2.28),(.07,.08,1.52),5)
    box((x,s*4.14,2.28+k*.73),(1.32,.08,.09),5)
 for y in [-2.7,2.7]:
  box((s*4,y,2),(.12,.15,3.86),4)
 for j in range(19):
  h=2.15-(j+.5)*2.15/19
  box((s*3.98,0,4+(j+.5)*2.15/19),(.16,8*h/2.15,.116),5)
 box((s*4.1,0,5.05),(.19,.21,2.1),4)
 for j in range(16):
  y=(j+.5)*.28
  for k in range(8):
   box(((k-3.5)*1.1,s*y,6.23-y*.5375),(1.098,.346,.097),random.choice([3,3,3,2]),rot(-s*.58,'X'))
 box((0,s*4.35,3.83),(8.9,.19,.22),4)
box((0,0,6.29),(8.98,.24,.18),4)
box((-2.5,1.6,5.98),(.67,.76,2.1),2)
box((-2.5,1.6,7.05),(.82,.91,.17),3)
union_gable_boxes()
finish('MorningGable',(5,-4,2))
b.ops.wm.save_as_mainfile(filepath=P+'/Gable.blend')
