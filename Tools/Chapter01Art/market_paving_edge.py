"""広場と街路の実形から、Landscapeへなじませる外周を焼く。"""

from hashlib import sha256
from math import ceil, floor, sin
from pathlib import Path
from struct import pack

from market_paving import MATERIAL


TEXTURE = '/Game/Evs/Art/Morning/T_EvsMarketPavingEdge'
CELL_CM = 10
FADE_CM = 85


def surfaces(u):
    system = u.get_editor_subsystem(u.EditorActorSubsystem)
    result = {}
    for actor in system.get_all_level_actors():
        label = actor.get_actor_label()
        if not label.startswith(('EVS_Plaza_TWN-000801_', 'EVS_Street_TWN-000801_')):
            continue
        for component in actor.get_components_by_class(u.DynamicMeshComponent):
            surface = component.get_material(0)
            if not surface or surface.get_path_name().split('.')[0] != MATERIAL:
                continue
            mesh = component.get_dynamic_mesh()
            if not mesh:
                raise RuntimeError('街路の三角形を読み取れません ' + label)
            transform = component.get_world_transform()
            faces = []
            for index in range(mesh.get_triangle_count()):
                valid, *vertices = u.GeometryScript_MeshQueries.get_triangle_positions(mesh, index)
                if not valid:
                    raise RuntimeError('街路の三角形番号が連続していません ' + label)
                faces.append(tuple(u.MathLibrary.transform_location(transform, p).to_tuple() for p in vertices))
            if label in result:
                raise RuntimeError('同名の街路があります ' + label)
            result[label] = faces
    if not result or not any(label.startswith('EVS_Plaza_') for label in result):
        raise RuntimeError('サイナス城下の広場と街路が見つかりません')
    return result


def power_of_two(size):
    return 1 << (size - 1).bit_length()


def mask_data(roads):
    points = [p for faces in roads.values() for triangle in faces for p in triangle]
    if not points:
        raise RuntimeError('広場と街路の面がありません')
    x0, y0 = (floor(min(p[axis] for p in points)/CELL_CM)*CELL_CM-2*CELL_CM for axis in (0,1))
    width, height = (
        power_of_two(ceil((max(p[axis] for p in points)-origin)/CELL_CM)+3)
        for axis, origin in enumerate((x0,y0))
    )
    if max(width,height) > 2048:
        raise RuntimeError('街路の範囲が大きすぎます')
    coverage = bytearray(width*height)
    for faces in roads.values():
        for face in faces:
            (ax,ay), (bx,by), (cx,cy) = (
                ((p[0]-x0)/CELL_CM,(p[1]-y0)/CELL_CM) for p in face
            )
            determinant = (bx-ax)*(cy-ay)-(by-ay)*(cx-ax)
            if abs(determinant) < 1.e-8:
                continue
            for y in range(floor(min(ay,by,cy)),ceil(max(ay,by,cy))):
                dy = y+.5-ay
                for x in range(floor(min(ax,bx,cx)),ceil(max(ax,bx,cx))):
                    dx = x+.5-ax
                    b = (dx*(cy-ay)-dy*(cx-ax))/determinant
                    c = ((bx-ax)*dy-(by-ay)*dx)/determinant
                    if b >= -1.e-7 and c >= -1.e-7 and b+c <= 1.0000001:
                        coverage[y*width+x] = 1

    # マスク外側からの距離を測る。重なる道路の境目は地面を見せない。
    east = [0] * (width*height)
    steps = ((-1,1),(-width,1),(-width-1,1.414),(-width+1,1.414))
    for index, covered in enumerate(coverage):
        if covered:
            east[index] = min(east[index+offset]+cost for offset,cost in steps)
    for index in range(len(coverage)-1,-1,-1):
        if coverage[index]:
            east[index] = min(east[index], *(east[index-offset]+cost for offset,cost in steps))
    result = bytearray(len(coverage))
    for index, distance in enumerate(east):
        if not coverage[index]:
            continue
        x,y = index%width,index//width
        # 砂利や踏み跡の縁を思わせる、10〜20cmほどの位置のゆらぎ。
        grit = 11*sin(.73*x+.47*y)+8*sin(.34*x-.82*y)
        weight = max(0., min(1., (distance*CELL_CM-9+grit)/FADE_CM))
        result[index] = round(255*weight*weight*(3-2*weight))
    return (x0,y0,width,height),result


def edge_texture(u, folder, dimensions, samples):
    _,_,width,height = dimensions
    folder = Path(folder)
    folder.mkdir(exist_ok=True, parents=True)
    source = folder/'T_EvsMarketPavingEdge.tga'
    source.write_bytes(pack('<BBBHHBHHHHBB',0,0,2,0,0,0,0,0,width,height,24,32)
                       + bytes(channel for sample in samples for channel in (sample,)*3))
    task = u.AssetImportTask()
    for key,value in dict(filename=str(source), destination_path=TEXTURE.rsplit('/',1)[0],
                          automated=True, save=False, replace_existing=True).items():
        task.set_editor_property(key,value)
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = u.load_asset(TEXTURE)
    if not isinstance(texture,u.Texture2D):
        raise RuntimeError('街路の外周テクスチャを読み込めません')
    for name,value in dict(srgb=False, compression_settings=u.TextureCompressionSettings.TC_MASKS,
                           address_x=u.TextureAddress.TA_CLAMP,address_y=u.TextureAddress.TA_CLAMP).items():
        texture.set_editor_property(name,value)
    u.EditorAssetLibrary.set_metadata_tag(texture,'EvsMarketPavingPixels',sha256(samples).hexdigest())
    if not u.EditorAssetLibrary.save_loaded_asset(texture,False):
        raise RuntimeError('街路の外周テクスチャを保存できません')
    return texture


def mapped_edge(u, material):
    ed = u.MaterialEditingLibrary

    def input_of(expression, expression_class):
        inputs = ed.get_inputs_for_material_expression(material,expression) if expression else []
        matches = [item for item in inputs if isinstance(item,expression_class)]
        if len(matches) != 1:
            raise RuntimeError('街路の外周材質の接続が変わりました')
        return matches[0]

    opacity = ed.get_material_property_input_node(material,u.MaterialProperty.MP_OPACITY_MASK)
    sample = input_of(opacity,u.MaterialExpressionTextureSample)
    if sample.get_editor_property('texture').get_path_name().split('.')[0] != TEXTURE:
        raise RuntimeError('街路の外周材質が別のテクスチャを参照しています')
    uv = input_of(sample,u.MaterialExpressionMultiply)
    offset = input_of(uv,u.MaterialExpressionSubtract)
    return (input_of(offset,u.MaterialExpressionConstant2Vector),
            input_of(uv,u.MaterialExpressionConstant2Vector))


def verify_edge(u):
    roads = surfaces(u)
    dimensions, samples = mask_data(roads)
    x0,y0,width,height = dimensions
    material = u.load_asset(MATERIAL)
    texture = u.load_asset(TEXTURE)
    if not texture or material.get_editor_property('blend_mode') != u.BlendMode.BLEND_MASKED:
        raise RuntimeError('街路の外周材質またはテクスチャを読み込めません')
    origin,scale = mapped_edge(u,material)
    if (abs(origin.get_editor_property('r')-x0) > .01
            or abs(origin.get_editor_property('g')-y0) > .01
            or abs(scale.get_editor_property('r')*width*CELL_CM-1) > .00001
            or abs(scale.get_editor_property('g')*height*CELL_CM-1) > .00001):
        raise RuntimeError('街路の外周材質の座標が一致しません')
    if u.EditorAssetLibrary.get_metadata_tag(texture,'EvsMarketPavingPixels') != sha256(samples).hexdigest():
        raise RuntimeError('再生成した街路の外周とテクスチャが一致しません')
    return dimensions,roads


def build_edge(u, work):
    roads = surfaces(u)
    dimensions, samples = mask_data(roads)
    x0,y0,width,height = dimensions
    library = u.EditorAssetLibrary
    ed = u.MaterialEditingLibrary
    material = u.load_asset(MATERIAL)
    if library.get_metadata_tag(material,'EvsMarketPaving') != '2':
        raise RuntimeError('世界座標に対応した市場材質を用意してください')
    bounds = ','.join(map(str,dimensions))
    if library.get_metadata_tag(material,'EvsMarketPavingEdge') == '1':
        origin,scale = mapped_edge(u,material)
        edge_texture(u,work,dimensions,samples)
        if library.get_metadata_tag(material,'EvsMarketPavingMaskBounds') != bounds:
            origin.set_editor_property('r',x0)
            origin.set_editor_property('g',y0)
            scale.set_editor_property('r',1/(width*CELL_CM))
            scale.set_editor_property('g',1/(height*CELL_CM))
            library.set_metadata_tag(material,'EvsMarketPavingMaskBounds',bounds)
            ed.recompile_material(material)
            if not library.save_loaded_asset(material,False):
                raise RuntimeError('街路の外周材質の座標を保存できません')
        return dimensions,roads
    texture = edge_texture(u,work,dimensions,samples)

    def node(kind,x,y,**props):
        value = ed.create_material_expression(material,getattr(u,'MaterialExpression'+kind),x,y)
        for key,setting in props.items():
            value.set_editor_property(key,setting)
        return value

    def link(source,target,pin='',output=''):
        if not ed.connect_material_expressions(source,output,target,pin):
            raise RuntimeError((source.get_name(),target.get_name(),pin))
        return target

    material.set_editor_property('blend_mode',u.BlendMode.BLEND_MASKED)
    world = node('WorldPosition',-1560,1250)
    xy = link(world,node('ComponentMask',-1350,1250,r=True,g=True,b=False,a=False))
    offset = link(xy,node('Subtract',-1150,1250),'A')
    link(node('Constant2Vector',-1350,1440,r=x0,g=y0),offset,'B')
    uv = link(offset,node('Multiply',-920,1250),'A')
    link(node('Constant2Vector',-1150,1440,r=1/(width*CELL_CM),g=1/(height*CELL_CM)),uv,'B')
    sample = link(uv,node('TextureSample',-690,1250,texture=texture,
                      sampler_type=u.MaterialSamplerType.SAMPLERTYPE_MASKS),'UVs')
    function = u.load_asset('/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA')
    dither = node('MaterialFunctionCall',-420,1250)
    if not dither.set_material_function(function):
        raise RuntimeError('地表の境界にDitherTemporalAAを割り当てられません')
    link(sample,dither,'Alpha Threshold','R')
    if not ed.connect_material_property(dither,'',u.MaterialProperty.MP_OPACITY_MASK):
        raise RuntimeError('地表の境界を材質へ接続できません')
    library.set_metadata_tag(material,'EvsMarketPavingEdge','1')
    library.set_metadata_tag(material,'EvsMarketPavingMaskBounds',bounds)
    ed.recompile_material(material)
    if not library.save_loaded_asset(material,False):
        raise RuntimeError('街路の境界を保存できません')
    return dimensions,roads


if __name__ == '__main__':
    import unreal

    if '-evsmarketpavingedge' not in unreal.SystemLibrary.get_command_line().lower().split():
        raise RuntimeError('街路の外周を更新する場合は -EvsMarketPavingEdge を指定してください')
    root = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    build_edge(unreal,root/'Work/Scratch/MarketPavingEdge')
