"""描画ありで新規生成した検証地図を退避し、共有側との入力の一致を記録する。"""
from pathlib import Path
import json
import shutil
import sys
from stage_ground import digest


def record(root,lab):
    if not lab.is_relative_to(root/'Work/Scratch') or lab.parts[-3:]!=('Work','Scratch','PaintLab'):
        raise ValueError(lab)
    text=(lab/'fresh_world.log').read_text(encoding='utf-8-sig',errors='replace')
    if '-RenderOffscreen' not in text or '-nullrhi' in text.lower() or 'レベルを作りました：世界 W1' not in text or 'Log file closed' not in text:
        raise RuntimeError('地形の合成を含む生成の完了を確認できません')
    inputs={}
    for sub in ('WorldData/W1','Config','Binaries/Win64'):
        for file in (root/sub).rglob('*'):
            if file.suffix not in ('.json','.ini','.modules','.dll'):continue
            path=file.relative_to(root)
            value=digest(file)
            if digest(lab/path)!=value:raise RuntimeError('検証コピーと相違 '+str(path))
            inputs[path.as_posix()]=value
    level=Path('Content/Evs/Maps/L_EvsWorld_W1.umap')
    backup=lab/'generated-backup.umap'
    with (lab/level).open('rb') as source,backup.open('xb') as dest:
        shutil.copyfileobj(source,dest)
    saved=digest(backup)
    if saved!=digest(lab/level):raise RuntimeError('退避失敗')
    with (lab/'fresh-generation.json').open('x',encoding='utf8') as f:
        json.dump(dict(inputs=inputs,map=saved,shared=digest(root/level)),f,indent=2)
    print('入力照合',len(inputs),'退避した地図',saved)


if __name__=='__main__':
    record(Path(__file__).resolve().parents[2],Path(sys.argv[1]).resolve())
