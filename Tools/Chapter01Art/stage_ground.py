"""UEの再読込で確定した植物と地表関連の追加専用。既存資産と地図は書き換えない。"""
import hashlib
import json
from pathlib import Path
import sys


def digest(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f,'sha256').hexdigest()


def main(write):
    root=Path(__file__).resolve().parents[2]
    lab=root/'Work/Scratch/PaintLab'
    if root!=Path('G:/UE/5.8/ElvatonSaga'):raise RuntimeError(root)
    registry=json.loads((lab/'chapter-dependencies.json').read_text(encoding='utf8'))
    level='/Game/Evs/Maps/L_EvsWorld_W1'
    art=root/'Content/Evs/Art'
    total=sum(p.stat().st_size for p in (art/'Quixel').rglob('*') if p.is_file())
    plants={'M_BeechFern_Ground','M_DeadLeaves_Ground','SM_BeechFern_04','SM_BeechFern_15',
            'SM_CloverVarieties_02','SM_DeadLeaves_04','SM_DeadLeaves_10'}
    plants.update('T_'+k+'_01_'+t for k in ('BeechFern','DeadLeaves','CloverVarieties') for t in ('BC','N'))
    new=[]
    for package,data in registry.items():
        if not package.startswith('/Game/') or '..' in package:raise ValueError(package)
        relative=Path('Content')/(package[6:]+('.umap' if package==level else '.uasset'))
        source,dest=lab/relative,root/relative
        if not source.resolve().is_relative_to(lab) or not dest.resolve().is_relative_to(root):raise ValueError(relative)
        if digest(source)!=data['sha256']:raise RuntimeError('検証後に変化 '+package)
        if package==level:continue
        if dest.exists():
            if digest(dest)!=data['sha256']:raise RuntimeError('既存資産と競合 '+package)
            continue
        if dest.parent==art/'Quixel/Plants' and dest.stem in plants:
            total+=source.stat().st_size
        elif not dest.is_relative_to(art/'Ground'):
            raise RuntimeError('未選定 '+package)
        new.append((source,dest,data['sha256']))
    if total>2_000_000_000:raise RuntimeError('外部素材が2GBを超えます')
    print('追加予定',len(new),'バイト',sum(s.stat().st_size for s,_,_ in new),'Quixel合計',total)
    if not write:return
    for source,dest,expected in new:
        dest.parent.mkdir(parents=True,exist_ok=True)
        with dest.open('xb') as f:f.write(source.read_bytes())
        if digest(dest)!=expected:raise RuntimeError(dest)
        print(dest.relative_to(root).as_posix())


if __name__=='__main__':
    main(sys.argv[1:]==['--add-only'])
