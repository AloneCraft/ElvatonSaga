"""検証コピー用。UEで作ったレイヤーの矩形領域を読み書きする。"""
import ctypes
from pathlib import Path


class GroundEditor:
    def __init__(self, landscape, dll, edit_name, *, read_only=False):
        import unreal as u
        root = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()
        dll = Path(dll).resolve()
        flags=set(u.SystemLibrary.get_command_line().lower().split())
        self.read_only=read_only
        preview=read_only and '-evsbrushpreview' in flags
        if (root != dll.parent or root.parts[-3:] != ("Work", "Scratch", "PaintLab")
                or dll.name != "Ground.dll" or (not preview and "-unattended" not in flags)):
            raise RuntimeError("専用の非表示検証コピーでのみ利用できます")
        self.land = landscape
        self.path = landscape.get_path_name()
        names = [str(e.get_name_bp()) for e in landscape.get_edit_layers_bp()]
        if names.count(edit_name) != 1:
            raise ValueError((edit_name, names))
        self.index = names.index(edit_name)
        self.dll = ctypes.CDLL(str(dll))
        self.dll.RegisterGround.argtypes = [ctypes.c_wchar_p]*2
        self.dll.GroundRegion.argtypes = [ctypes.c_wchar_p]*2 + [ctypes.c_int]*5 + [
            ctypes.POINTER(ctypes.c_uint8), ctypes.c_int, ctypes.c_int]
        if preview:
            try:
                self._add_preview = self.dll.AddGroundPreview
                self._remove_preview = self.dll.RemoveGroundPreview
            except AttributeError as error:
                raise RuntimeError('現在の Ground.cpp から Ground.dll を作り直してください') from error
            self._add_preview.argtypes = [ctypes.c_wchar_p, ctypes.c_wchar_p,
                                         ctypes.POINTER(ctypes.c_double), ctypes.c_int]
            self._add_preview.restype = ctypes.c_int
            self._remove_preview.argtypes = [ctypes.c_int]
            self._remove_preview.restype = ctypes.c_int

    def register(self, name):
        if self.read_only:raise RuntimeError('プレビュー中は層を登録できません')
        import unreal as u
        path = "/Game/Evs/Art/Ground/LI_"+name
        lib = u.EditorAssetLibrary
        if lib.does_asset_exist(path) and not lib.load_asset(path):
            raise RuntimeError(path)
        rc = self.dll.RegisterGround(self.path, name)
        if rc < 0:
            raise RuntimeError((name, rc))
        obj = u.load_asset(path)
        if not obj or str(obj.get_editor_property("layer_name")) != name:
            raise RuntimeError(path)
        if obj.get_editor_property("blend_method") != u.LandscapeTargetLayerBlendMethod.NONE:
            raise RuntimeError("独立した重みを使う設定ではありません")
        if not lib.save_loaded_asset(obj, False):
            raise RuntimeError("レイヤー保存失敗 "+path)

    def add_preview(self, mesh, transforms):
        coordinates = [
            value
            for t in transforms
            for value in (*t.translation.to_tuple(), *t.rotation.to_tuple(), *t.scale3d.to_tuple())
        ]
        data = (ctypes.c_double * len(coordinates))(*coordinates)
        handle = self._add_preview(self.path, mesh.get_path_name(), data, len(transforms))
        if handle <= 0:
            raise RuntimeError(('一時表示の作成', handle))
        return handle

    def remove_preview(self, handle):
        result = self._remove_preview(handle)
        if result:
            raise RuntimeError(('一時表示の撤去', handle, result))

    def region(self, name, rect, weights=None):
        if self.read_only and weights is not None:raise RuntimeError('プレビュー中は塗装を書き換えられません')
        x, y, width, height = rect
        count = width*height
        if min(width,height)<1 or count>65536**2//16 or (weights is not None and len(weights)!=count):
            raise ValueError(rect)
        buf = (ctypes.c_uint8*count)()
        if weights is not None:
            ctypes.memmove(buf, bytes(weights), count)
        rc = self.dll.GroundRegion(self.path, name, self.index, x,y,width,height,buf,count,int(weights is not None))
        if rc:
            raise RuntimeError((name,rect,rc))
        return bytes(buf)
