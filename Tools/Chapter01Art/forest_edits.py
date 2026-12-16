"""林床の自動配置とUEで変更した配置を照合する。位置はcm、回転は四元数。"""
from collections import Counter,defaultdict
from hashlib import sha256
from math import isfinite
import json

def identity(key,x,y):
    # 塗装の強さや地形への接地によって変わらない、生成前の平面座標。
    return f'{key}/{round(x*100000)}/{round(y*100000)}'

def signature(row):
    key,*values=row
    if not isinstance(key,str) or not key or len(values)!=10 or not all(isfinite(v) for v in values):
        raise ValueError('林床の配置値が不正')
    q=values[3:7]
    if abs(sum(v*v for v in q)-1)>.002:raise ValueError('林床の回転が不正')
    if q[max(range(4),key=lambda i:abs(q[i]))]<0:q=[-v for v in q]
    return (key,*(round(v*100) for v in values[:3]),*(round(v*10000) for v in q+values[7:]))

def stamp(auto,removed,manual):
    if set(removed)&set(auto) or len(removed)!=len(set(removed)):
        raise ValueError('削除した林床が重複')
    for k,row in auto.items():
        if k.split('/')[0]!=row[0]:raise ValueError('林床の形状が不一致')
        signature(row)
    for row in manual:signature(row)
    record=dict(version=1,auto=auto,removed=sorted(removed),manual=manual)
    raw=json.dumps(record,separators=(',',':'),sort_keys=True,allow_nan=False)
    record['digest']=sha256(raw.encode()).hexdigest()
    return record

def validate(record):
    if record.get('version')!=1 or record!=stamp(record['auto'],record['removed'],record['manual']):
        raise ValueError('林床の記録が変更されています')

def observe(record,actual):
    """並び替えを許容し、取り除いた元の点と追加・移動先を記録する。"""
    validate(record)
    present=defaultdict(list)
    for row in actual:present[signature(row)].append(row)
    removed=set(record['removed'])
    unchanged={}
    for key,row in record['auto'].items():
        bucket=present[signature(row)]
        if bucket:unchanged[key]=bucket.pop()
        else:removed.add(key)
    manual=[row for bucket in present.values() for row in bucket]
    return stamp(unchanged,removed,manual)

def plan(record,candidates):
    """消去した点を塗装が戻るまで保持し、手作業で置いた形状は別に残す。"""
    removed=set()
    manual=[]
    if record is not None:
        validate(record)
        removed.update(record['removed'])
        manual=record['manual']
    result={}
    for item in candidates:
        k=identity(*item[:3])
        if k in removed:continue
        if k in result:raise ValueError('林床の生成点が重複 '+k)
        result[k]=item
    return result,manual,removed

def matches(record,actual):
    validate(record)
    expected=Counter(map(signature,record['auto'].values()))
    expected.update(map(signature,record['manual']))
    return expected==Counter(map(signature,actual))
