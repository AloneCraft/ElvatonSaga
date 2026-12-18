"""地図を作り直しても、手で消した画素を含めて復元する。重みは各層8bit。"""
from dataclasses import dataclass
from hashlib import sha256
import base64
import zlib


def validate(geometry, layers):
    w, h = geometry["size"]
    if min(w, h) < 1 or not layers or any(len(v) != w*h for v in layers.values()):
        raise ValueError("レイヤー寸法が一致しません")
    if not all(isinstance(v, bytes) for v in layers.values()):
        raise TypeError("重みは8bitのバイト列で渡してください")


def pack(buf):
    return {"sha256": sha256(buf).hexdigest(),
            "bytes": base64.b64encode(zlib.compress(buf, 9)).decode("ascii")}


def unpack(record):
    data = zlib.decompress(base64.b64decode(record["bytes"], validate=True))
    if sha256(data).hexdigest() != record["sha256"]:
        raise ValueError("保存した重みが破損しています")
    return data


def plant_baseline(state, record):
    """補助配置を足す前に、自動の草木を作った地面の重み。"""
    saved = record.get("plant_baseline")
    if saved is None:
        return state.applied
    if saved.keys() != state.applied.keys():
        raise ValueError("草木を作った地面の層が一致しません")
    layers = {name: unpack(value) for name, value in saved.items()}
    validate(state.geometry, layers)
    return layers


@dataclass
class PaintState:
    geometry: dict
    applied: dict
    manual: bytes

    @classmethod
    def start(cls, geometry, generated):
        validate(geometry, generated)
        return cls(geometry, generated.copy(), bytes(len(next(iter(generated.values())))))

    def refresh(self, geometry, observed, generated, excluded=None, release=None):
        """前回反映済みの実測と今回の実測との差を手編集として扱う。
        層間の重みの関係を守るため、変更のあった画素は全層一緒に保持する。
        """
        if geometry != self.geometry or self.applied.keys() != observed.keys() or observed.keys() != generated.keys():
            raise ValueError("地形の位置・解像度または層構成が変更されています。再投影が必要です")
        validate(geometry, observed)
        validate(geometry, generated)
        n = len(self.manual)
        for mask in (excluded, release):
            if mask is not None and len(mask) != n:
                raise ValueError("範囲指定の寸法が一致しません")
        edits = bytearray(self.manual)
        for name, previous in self.applied.items():
            current = observed[name]
            if current != previous:
                for i, (a, b) in enumerate(zip(previous, current)):
                    if a != b:
                        edits[i] = 1
        if release is not None:
            for i, v in enumerate(release):
                if v:
                    edits[i] = 0
        locked = [i for i, v in enumerate(edits) if v]
        conflicts = [i for i in locked if excluded is not None and excluded[i]]
        merged = {}
        for name, buf in generated.items():
            result = bytearray(buf)
            for i in locked:
                result[i] = observed[name][i]
            merged[name] = bytes(result)
        return PaintState(geometry, merged, bytes(edits)), conflicts

    def export(self):
        return {"version": 1, "geometry": self.geometry, "manual": pack(self.manual),
                "applied": {k: pack(v) for k, v in self.applied.items()}}

    @classmethod
    def restore(cls, obj):
        if obj["version"] != 1:
            raise ValueError("未対応の保存形式です")
        state = cls(obj["geometry"], {k: unpack(v) for k, v in obj["applied"].items()}, unpack(obj["manual"]))
        validate(state.geometry, state.applied)
        validate(state.geometry, {"manual": state.manual})
        if any(v > 1 for v in state.manual):
            raise ValueError("保護範囲が不正です")
        return state
