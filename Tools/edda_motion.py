"""エルダのリグ付き GLB から、UE 取り込み用の動きを作る。"""

from argparse import ArgumentParser
from collections import defaultdict
import json
from math import acos, cos, pi, sin, sqrt, tau
from pathlib import Path
import struct


# 同じ脚に沿う補助骨も、リグをそのまま使って同じ位相で動かす。
LEGS = (
    ((12, 11, 10, 9, 8, 7), 0.0),
    ((22, 21, 20, 19, 18), 0.5),
    ((26, 25, 24, 23), 0.0),
    ((50, 49, 48, 47, 46, 45), 0.5),
    ((31, 30, 29, 28, 27), 0.5),
    ((54, 53, 52, 51), 0.5),
    ((36, 35, 34, 33, 32), 0.0),
    ((44, 43, 42, 41), 0.0),
    ((75, 74), 0.0),
    ((40, 39, 38, 37), 0.5),
    ((68, 67, 66, 65, 64), 0.5),
    ((17, 16, 15, 14, 13), 0.5),
    ((6, 5, 4, 3, 2, 1, 0), 0.5),
)
HAIR = ((86, 82, 81), (83,), (84,), (85,), (89, 88), (92, 91), (77,),
        (78,), (79,), (80,), (87,), (90,), (93,), (94,), (95,))
CLIPS = {'AS_Elda_Idle': 90, 'AS_Elda_Scuttle': 24, 'AS_Elda_Strike': 36}
ROOT = 99


def add(a, b):
    return tuple(x+y for x, y in zip(a, b))


def sub(a, b):
    return tuple(x-y for x, y in zip(a, b))


def scale(v, s):
    return tuple(x*s for x in v)


def dot(a, b):
    return sum(x*y for x, y in zip(a, b))


def unit(v):
    return scale(v, 1/sqrt(dot(v, v)))


def qmul(a, b):
    x, y, z, w = a
    i, j, k, l = b
    return (w*i+x*l+y*k-z*j, w*j-x*k+y*l+z*i,
            w*k+x*j-y*i+z*l, w*l-x*i-y*j-z*k)


def inverse(q):
    return (-q[0], -q[1], -q[2], q[3])


def rotate(q, v):
    return qmul(qmul(q, (*v, 0)), inverse(q))[:3]


def aim(a, b):
    x, y, z = unit(a)
    i, j, k = unit(b)
    return unit((y*k-z*j, z*i-x*k, x*j-y*i, 1+x*i+y*j+z*k))


def axis_angle(axis, angle):
    return (*scale(axis, sin(angle/2)), cos(angle/2))


def limit_joint(reference_rotation, rotation, radians):
    reference_rotation = unit(reference_rotation)
    rotation = unit(rotation)
    alignment = dot(reference_rotation, rotation)
    if alignment < 0:
        rotation = scale(rotation, -1)
    angle = acos(min(1, abs(alignment)))
    if angle <= radians/2:
        return rotation
    t = radians/(2*angle)
    return add(scale(reference_rotation, sin((1-t)*angle)/sin(angle)), scale(rotation, sin(t*angle)/sin(angle)))


def stride(cycle):
    # 接地中は一定速度で後ろへ送る。空中だけ前へ戻す。
    support = .64
    travel = .135
    if cycle < support:
        return (0, 0, travel*(.5-cycle/support))
    t = (cycle-support)/(1-support)
    eased = t*t*(3-2*t)
    return (0, .054*sin(pi*t)**2, travel*(eased-.5))


def solve(rest, start, target):
    lengths = [sqrt(dot(sub(b, a), sub(b, a))) for a, b in zip(rest, rest[1:])]
    if dot(sub(target, start), sub(target, start)) > sum(lengths)**2:
        target = add(start, scale(unit(sub(target, start)), sum(lengths)*.999))
    initial = [add(p, sub(start, rest[0])) for p in rest]
    points = initial.copy()
    for _ in range(12):
        # 元の関節の曲がり側に寄せ、伸びきった脚が裏側へ折れるのを抑える。
        points[1:-1] = [add(scale(a, .33), scale(b, .67)) for a, b in zip(initial[1:-1], points[1:-1])]
        points[-1] = target
        for j in range(len(points)-2, -1, -1):
            points[j] = add(points[j+1], scale(unit(sub(points[j], points[j+1])), lengths[j]))
        points[0] = start
        for j in range(1, len(points)):
            points[j] = add(points[j-1], scale(unit(sub(points[j], points[j-1])), lengths[j-1]))
    return points


def reference(document):
    nodes = document['nodes']
    rest, parents = {}, {}

    def visit(index, parent, offset, orientation):
        node = nodes[index]
        if 'matrix' in node or any(abs(value-1) > .00001 for value in node.get('scale', (1, 1, 1))):
            raise ValueError(f'変換が異なる骨 {node.get("name")}')
        location = add(offset, rotate(orientation, node.get('translation', (0, 0, 0))))
        rotation = qmul(orientation, node.get('rotation', (0, 0, 0, 1)))
        rest[index] = (location, rotation)
        parents[index] = parent
        for child in node.get('children', []):
            visit(child, index, location, rotation)

    for index in document['scenes'][document['scene']]['nodes']:
        visit(index, None, (0, 0, 0), (0, 0, 0, 1))
    return rest, parents


def tracked_pose(rest, parents, nodes, clip, t):
    walk = clip == 'AS_Elda_Scuttle'
    strike = clip == 'AS_Elda_Strike'
    windup = sin(pi*t/.37)**2 if strike and 0 < t < .37 else 0
    thrust = sin(pi*(t-.33)/.50)**2 if strike and .33 < t < .83 else 0
    root_offset = (0, .007*sin(tau*t*(2 if walk else 1))-.027*windup, .081*thrust-.024*windup)
    result = {(ROOT, 'translation'): add(nodes[ROOT]['translation'], root_offset)}
    for chain, phase in LEGS:
        original = [rest[index][0] for index in chain]
        side, _, front = original[-1]
        if walk:
            offset = stride((t+phase+.075*front/.35) % 1)
        elif strike and front > .14:
            offset = (side*.22*windup, .10*windup+.014*thrust, .135*thrust)
        else:
            offset = (0, 0, 0)
        parents_orientation = rest[parents[chain[0]]][1]
        # 短い補助骨が、足先まで届く主骨格を引っ張らないようにする。
        if len(chain) < 3:
            offset = scale(offset, .45)
        points = solve(original, add(original[0], root_offset), add(original[-1], offset))
        for index, a, b, c, d in zip(chain, original, original[1:], points, points[1:]):
            orientation = qmul(aim(sub(b, a), sub(d, c)), rest[index][1])
            local = qmul(inverse(parents_orientation), orientation)
            reference_rotation = nodes[index].get('rotation', (0, 0, 0, 1))
            local = limit_joint(reference_rotation, local, .43)
            result[index, 'rotation'] = local
            parents_orientation = qmul(parents_orientation, local)
    for strand, chain in enumerate(HAIR):
        for depth, index in enumerate(chain):
            phase = tau*t-strand*1.18-depth*.93
            curl = (.11+.07*depth+.05*thrust)*sin(phase)
            twist = (.055+.035*depth)*cos(phase+.47)
            current = nodes[index].get('rotation', (0, 0, 0, 1))
            result[index, 'rotation'] = qmul(current, qmul(axis_angle((0, 0, 1), curl), axis_angle((1, 0, 0), twist)))
    return result


def build(source, output):
    data = source.read_bytes()
    json_len = struct.unpack_from('<I', data, 12)[0]
    document = json.loads(data[20:20+json_len])
    binary = bytearray(data[28+json_len:])
    rest, parents = reference(document)
    nodes = document['nodes']
    skin = document['skins'][0]['joints']
    if len(skin) != 100 or nodes[ROOT]['name'] != 'tripo::Root' or nodes[96]['name'] != 'bone_80':
        raise ValueError('エルダの100骨リグと一致しません')

    def accessor(values, components, bounds=None):
        view = len(document['bufferViews'])
        document['bufferViews'].append(dict(buffer=0, byteOffset=len(binary), byteLength=len(values)*4))
        binary.extend(struct.pack(f'<{len(values)}f', *values))
        result = dict(bufferView=view, componentType=5126, count=len(values)//components,
                      type={1: 'SCALAR', 3: 'VEC3', 4: 'VEC4'}[components])
        if bounds is not None:
            result.update(min=[bounds[0]], max=[bounds[1]])
        document['accessors'].append(result)
        return len(document['accessors'])-1

    animations = []
    for clip, frames in CLIPS.items():
        time = accessor([frame/30 for frame in range(frames+1)], 1, (0, frames/30))
        tracks = defaultdict(list)
        for frame in range(frames+1):
            for key, value in tracked_pose(rest, parents, nodes, clip, frame/frames).items():
                tracks[key].extend(value)
        animation = dict(name=clip, channels=[], samplers=[])
        for (bone, path), values in tracks.items():
            animation['channels'].append(dict(sampler=len(animation['samplers']), target=dict(node=bone, path=path)))
            animation['samplers'].append(dict(input=time, output=accessor(values, 4 if path == 'rotation' else 3)))
        animations.append(animation)
    document['animations'] = animations
    document['buffers'][0]['byteLength'] = len(binary)
    metadata = json.dumps(document, ensure_ascii=False, separators=(',', ':')).encode('utf8')
    metadata += b' ' * (-len(metadata) % 4)
    output.write_bytes(struct.pack('<4sII', b'glTF', 2, 28+len(metadata)+len(binary))
                       + struct.pack('<I4s', len(metadata), b'JSON') + metadata
                       + struct.pack('<I4s', len(binary), b'BIN\0') + binary)


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    build(args.source, args.output)
