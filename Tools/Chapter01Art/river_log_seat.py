"""通行止めの倒木を、両端の底の形と地形から傾ける。寸法はcm。"""
from math import atan2, cos, degrees, radians, sin
from random import Random


def supports(u, asset):
    """実際の描画用頂点から幹の長軸に沿った下端を得る。"""
    mesh = u.DynamicMesh()
    lod = u.GeometryScriptMeshReadLOD()
    lod.set_editor_property('lod_type', u.GeometryScriptLODType.RENDER_DATA)
    _, status = u.GeometryScript_AssetUtils.copy_mesh_from_static_mesh_v2(
        asset, mesh, u.GeometryScriptCopyMeshFromAssetOptions(), lod, False)
    if status != u.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError('倒木の描画用の形状を読み取れません')
    b = asset.get_bounds()
    bins = [[] for _ in range(16)]
    for i in range(mesh.get_triangle_count()):
        valid, *verts = u.GeometryScript_MeshQueries.get_triangle_positions(mesh, i)
        if valid:
            for v in verts:
                slot = int((v.x-b.origin.x)*8/b.box_extent.x+8)
                bins[max(0,min(15,slot))].append(v.to_tuple())
    if not all(bins):
        raise RuntimeError('幹の長軸に空の区間があります')
    return [min(row, key=lambda p:(p[2],p[0],p[1])) for row in bins]


def fit(low, bounds, xy, yaw, scale, height, line, label):
    """平面の基準点と横幅を保ち、両端の支持点を少しだけ地中に収める。"""
    from bank_stone import nearest
    x,y = xy
    sx,sy,sz = scale
    angle = radians(yaw)
    c,s = cos(angle), sin(angle)
    rng = Random(label+'-fallen')
    sz *= rng.uniform(.57,.91)
    depth = rng.uniform(8,16)
    def sample(pitch):
        cp,sp = cos(pitch),sin(pitch)
        def world(point):
            a,b,h = point
            along = sx*a-sp*sz*h
            return x+c*along-s*sy*b, y+s*along+c*sy*b, sp*sx*a/cp+cp*sz*h
        for corner in bounds:
            px,py,_ = world(corner)
            if nearest(px,py,line)[0] > 80.:
                return None
        gaps = []
        for point in low:
            px,py,pz = world(point)
            gaps.append(pz-height(px,py))
        left = min(range(5),key=gaps.__getitem__)
        right = min(range(12,16),key=gaps.__getitem__)
        z = -max(gaps[left],gaps[right])-depth
        return z,[g+z for g in gaps],left,right
    pitch = 0.
    best = None
    for _ in range(9):
        hit = sample(pitch)
        if hit is None:
            pitch *= .8
            continue
        z,gaps,left,right = hit
        diff = gaps[left]-gaps[right]
        if best is None or abs(diff)<best[0]:
            best = abs(diff),pitch,z,gaps
        if abs(diff)<.5:
            break
        pitch += atan2(diff,sx*(low[right][0]-low[left][0]))
        pitch = max(-.52,min(.52,pitch))
    if not best:
        raise RuntimeError('倒木が元の障害物の幅を超えます '+label)
    _,pitch,z,gaps = best
    # 川岸の小さな盛り上がりに両端だけが乗った場合は、幹の中央の浮きを抑える。
    sink = max(0.,max(gaps)-62.)
    return dict(pitch=degrees(pitch), scale=(sx/cos(pitch),sy,sz),
                z=z-sink, gaps=[value-sink for value in gaps])


def align(u, world, actors, root, registry, log, *, verify=False):
    """登録済みの倒木の平面位置と当たりを保持し、地形だけを参照する。"""
    from itertools import product
    from ground_chapter import read

    sketch = read(root/'WorldData/W1/sketch.json')
    modules = read(registry/'modules.json')
    objects = {}
    for a in actors:
        label = a.get_actor_label()
        if label.startswith('MQ_FallenFirTree_'):
            if label in objects:
                raise RuntimeError('倒木の名前が重複しています '+label)
            objects[label] = a
    asset = u.load_asset('/Game/Evs/Art/Quixel/SM_FallenFirTree')
    low = supports(u,asset)
    b = asset.get_bounds()
    corners = list(product(*[(v-e,v+e) for v,e in zip(b.origin.to_tuple(),b.box_extent.to_tuple())]))
    ignore = [a for a in actors if not isinstance(a,u.LandscapeProxy)]
    V = u.Vector

    def height(x,y):
        hit = u.SystemLibrary.line_trace_single(world,V(x,y,90000),V(x,y,-10000),
            u.TraceTypeQuery.ECC_VISIBILITY,True,ignore,u.DrawDebugTrace.NONE,True)
        if not hit or not isinstance(hit.to_tuple()[9],u.LandscapeProxy):
            raise RuntimeError(('倒木の下の地形がありません',x,y))
        return hit.to_tuple()[4].z

    changes = {}
    checked = set()
    for barrier in sketch['barriers']:
        if barrier['kind']!='log' or barrier['id'] not in modules:
            continue
        line = [(p['x']*100,p['y']*100) for p in barrier['points']]
        for row in modules[barrier['id']]['members']:
            if row['mesh']!='SM_FallenFirTree' or row['policy']!='follow-line':
                continue
            label = row['label']
            if label in checked:
                raise RuntimeError('倒木の登録が重複しています '+label)
            checked.add(label)
            a = objects[label]
            c, = a.get_components_by_class(u.StaticMeshComponent)
            t = a.get_actor_transform()
            r = t.rotation.rotator()
            x,y = t.translation.x,t.translation.y
            yaw = row['yaw_deg']
            # 登録座標は元の外接箱の中心。メッシュ原点は幹の根元寄りにある。
            dx,dy = b.origin.x*row['scale_mesh'][0],b.origin.y*row['scale_mesh'][1]
            ca,sa = cos(radians(yaw)),sin(radians(yaw))
            px,py = row['position_m'][:2]
            if (c.get_editor_property('static_mesh')!=asset or a.get_actor_enable_collision()
                    or abs(x+ca*dx-sa*dy-line[0][0]-px*100)>.1
                    or abs(y+sa*dx+ca*dy-line[0][1]-py*100)>.1
                    or str(c.get_collision_profile_name())!='NoCollision'
                    or abs((r.yaw-yaw+180)%360-180)>.01 or abs(r.roll)>.01
                    or abs(t.scale3d.y-row['scale_mesh'][1])>.0001):
                raise RuntimeError('倒木の登録内容と異なります '+label)
            spec = fit(low,corners,(x,y),yaw,row['scale_mesh'],height,line,label)
            if (abs(r.pitch-spec['pitch'])<.01 and abs(t.translation.z-spec['z'])<.25
                    and max(abs(a-b) for a,b in zip(t.scale3d.to_tuple(),spec['scale']))<.0001):
                continue
            if verify or abs(r.pitch)>.01 or max(abs(a-b) for a,b in zip(t.scale3d.to_tuple(),row['scale_mesh']))>.0001:
                raise RuntimeError('倒木の傾きまたは寸法が異なります '+label)
            changes[label] = u.Transform(V(x,y,spec['z']),u.Rotator(pitch=spec['pitch'],yaw=yaw),V(*spec['scale']))
    if not checked or checked != set(objects):
        raise RuntimeError('障害物の倒木の一覧と登録が一致しません')
    for label,t in changes.items():
        obj = objects[label]
        obj.modify()
        obj.set_actor_transform(t,False,True)
    log('川の倒木の接地を更新',len(changes))
    return len(changes)
