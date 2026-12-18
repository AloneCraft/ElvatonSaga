"""舟と桟橋の位置に沿って、地形を変えずに湿った泥の接地跡を重ねる。"""

from math import ceil, cos, exp, hypot, radians, sin

from ferry_hull import hull_width
from town_foundations import ground_patch_material

LABEL = 'Morning_FerryMud'
TAG = 'EvsFerryMud'
MATERIAL = '/Game/Evs/Art/Ground/M_EvsFerryMud'


def weight(x,y,posts):
    # 船底と杭の周囲の細粒は湿り、外側の砂利へ向け色を落とす。
    outside = hypot(max(0.,abs(x)-3.8),max(0.,abs(y)-hull_width(min(abs(x),4.),0)))
    hull = .96*exp(-(outside/(.38+.095*sin(4.8*x+3.2*y)))**2)
    dock = max(.80*exp(-((hypot(x-px,y-py)/.38)**2)) for px,py in posts)
    return max(0.,max(hull,dock)-.085)


def build(u,world,actors,log,*,verify=False):
    named = {actor.get_actor_label():actor for actor in actors}
    boat = named['Morning_Ferry']
    posts = [named[f'MQ_WoodenPost_{i}'].get_actor_location() for i in range(1,7)]
    origin = boat.get_actor_location()
    if any((post-origin).length()>1200 for post in posts):
        raise RuntimeError('桟橋の杭が渡し舟から離れています')
    scale = boat.get_actor_scale3d()
    if max(abs(value-1) for value in scale.to_tuple())>.01:
        raise RuntimeError('渡し舟の倍率が変わりました')
    yaw = radians(boat.get_actor_rotation().yaw)
    c,s = cos(yaw),sin(yaw)
    local_posts = [((p.x-origin.x)*c/100+(p.y-origin.y)*s/100,
                    (p.y-origin.y)*c/100-(p.x-origin.x)*s/100) for p in posts]
    old = [actor for actor in actors if actor.get_actor_label()==LABEL or actor.actor_has_tag(TAG)]
    if old or verify:
        actor, = old
        component, = actor.get_components_by_class(u.ProceduralMeshComponent)
        assert actor.get_actor_label()==LABEL and actor.actor_has_tag(TAG)
        assert (actor.get_actor_location()-origin).length()<.1
        assert not actor.get_actor_enable_collision() and str(component.get_collision_profile_name())=='NoCollision'
        assert component.get_num_sections()==1 and component.get_material(0).get_path_name().split('.')[0]==MATERIAL
        return

    v = u.Vector
    ignore = [actor for actor in actors if not isinstance(actor,u.LandscapeProxy)]
    vertices, triangles, normals, coords, colors = [], [], [], [], []
    step = .18
    x0 = min(-5.,min(x for x,_ in local_posts)-.72)
    y0 = min(-2.6,min(y for _,y in local_posts)-.72)
    width = 1+ceil((max(5.,max(x for x,_ in local_posts)+.72)-x0)/step)
    height = 1+ceil((max(2.6,max(y for _,y in local_posts)+.72)-y0)/step)
    vertices_by_cell = {}
    for j in range(height):
        y = y0+j*step
        for i in range(width):
            x = x0+i*step
            alpha = weight(x,y,local_posts)
            if alpha<=.001 and all(weight(x+dx,y+dy,local_posts)<=.001
                                   for dx,dy in ((step,0),(-step,0),(0,step),(0,-step))):
                continue
            wx,wy = origin.x+100*(c*x-s*y),origin.y+100*(s*x+c*y)
            hit = u.SystemLibrary.line_trace_single(world,v(wx,wy,9000),v(wx,wy,-5000),
                    u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
            if not hit or not isinstance(hit.to_tuple()[9],u.LandscapeProxy):
                raise RuntimeError(('渡し場の地形が見つかりません',wx,wy))
            location = hit.to_tuple()[4]
            # 細分割した面を地形に沿わせ、輪郭は透明度で砂利へなじませる。
            vertices_by_cell[i,j] = len(vertices)
            vertices.append(location-origin+v(0,0,5.2))
            normals.append(v(0,0,1))
            coords.append(u.Vector2D(x,y))
            colors.append(u.LinearColor(1,1,1,alpha))
    for i,j in vertices_by_cell:
        for cells in (((i,j),(i+1,j+1),(i+1,j)),((i,j),(i,j+1),(i+1,j+1))):
            if all(cell in vertices_by_cell for cell in cells):
                triangles.extend(vertices_by_cell[cell] for cell in cells)
    assert triangles and all(colors[index].a<.001 for (i,j),index in vertices_by_cell.items()
                            if i in (0,width-1) or j in (0,height-1))
    material = ground_patch_material(u,MATERIAL,TAG,'HeavyMud',154.,(.55,.46,.36),.73)
    api = u.get_editor_subsystem(u.EditorActorSubsystem)
    ss = u.get_engine_subsystem(u.SubobjectDataSubsystem)
    actor = api.spawn_actor_from_class(u.Actor,origin)
    try:
        root = ss.k2_gather_subobject_data_for_instance(actor)[0]
        handle,error = ss.add_new_subobject(u.AddNewSubobjectParams(parent_handle=root,new_class=u.ProceduralMeshComponent))
        mesh = u.SubobjectDataBlueprintFunctionLibrary.get_object(ss.k2_find_subobject_data_from_handle(handle))
        if not mesh:
            raise RuntimeError(str(error))
        mesh.create_mesh_section_linear_color(0,vertices,triangles,normals,coords,[],[],[],colors,[],False,False)
        mesh.set_material(0,material)
        mesh.set_collision_profile_name('NoCollision')
        mesh.set_editor_property('cast_shadow',False)
        actor.set_actor_enable_collision(False)
        actor.set_folder_path('EVS/美術/第01章')
        actor.set_editor_property('tags',[u.Name(TAG)])
        actor.set_actor_label(LABEL)
    except Exception:
        api.destroy_actor(actor)
        raise
    result = dict(triangles=len(triangles)//3,posts=len(posts),origin=origin.to_tuple(),yaw=yaw)
    log('渡し場の湿った泥',result)
    return result
