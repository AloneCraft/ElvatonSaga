"""UEから読み出した形式の位置・回転・倍率を使う再生成試験。"""
from copy import deepcopy
import json
import unittest
from forest_edits import identity,stamp,observe,matches,plan
from forest_floor import clusters

def sample(key,x,y):
    return [key,x*100,y*100,1700.,0.,0.,0.,1.,1.,1.,1.]

class ForestEdits(unittest.TestCase):
    def setUp(self):
        self.geo=dict(origin=[-12,-12],spacing=1,size=[25,25])
        self.layers={k:bytearray(625) for k in ('Trail','Riverbed','ForestFloor','BankGrowth','Meadow')}
        self.layers['ForestFloor'][:]=bytes([255])*625
        self.trees=[(-6,0),(6,0)]
        self.before=self.candidates()
        self.auto={identity(*p[:3]):sample(*p[:3]) for p in self.before}
        self.record=stamp(self.auto,[],[])

    def candidates(self):
        return list(clusters(self.geo,self.layers,self.trees))

    def test_edit_repaint_and_restore(self):
        existing=list(self.auto.values())
        moved=deepcopy(existing[0])
        moved[1]+=10
        moved[8]=1.3
        added=sample('BeechFern_04',-6,2)
        actual=[moved,added,*existing[2:]]
        changed=observe(self.record,reversed(actual))
        self.assertTrue(matches(changed,actual))
        self.assertEqual(len(changed['removed']),2)
        self.assertCountEqual(changed['manual'],[moved,added])
        # 塗装が消えても手置きを保持し、塗り直しても移動元・削除済みの草を復活させない。
        self.layers['Trail'][:]=bytes([255])*625
        auto,manual,removed=plan(changed,self.candidates())
        self.assertFalse(auto)
        self.assertCountEqual(manual,[moved,added])
        saved=json.loads(json.dumps(stamp({},removed,manual)))
        self.layers['Trail'][:]=bytes(625)
        after,manual,removed=plan(saved,self.candidates())
        self.assertEqual(list(after.values()),self.before[2:])
        self.assertCountEqual(manual,[moved,added])
        self.assertEqual(len(removed),2)

    def test_order_sign_and_duplicate(self):
        actual=deepcopy(list(self.auto.values()))
        actual[0][7]=-1
        actual.reverse()
        self.assertTrue(matches(self.record,actual))
        changed=observe(self.record,actual+[actual[0]])
        self.assertEqual(changed['removed'],[])
        self.assertEqual(changed['manual'],[actual[0]])
        # 手置きの複製を消す操作を保持する。
        self.assertEqual(observe(changed,actual)['manual'],[])

    def test_changed_ground_and_new_tree(self):
        edit=observe(self.record,list(self.auto.values())[1:])
        self.trees.append((0,7))
        auto,manual,deleted=plan(edit,self.candidates())
        self.assertFalse(manual)
        self.assertGreater(len(auto),len(self.before))
        self.assertNotIn(next(iter(self.auto)),auto)
        self.assertEqual(len(deleted),1)

    def test_invalid_data(self):
        broken=deepcopy(self.record)
        next(iter(broken['auto'].values()))[2]+=1
        with self.assertRaises(ValueError):plan(broken,self.before)
        with self.assertRaises(ValueError):plan(None,self.before+self.before)
        with self.assertRaises(ValueError):observe(self.record,[sample('BeechFern_04',float('nan'),2)])


    def test_joint_paint_and_instance_export(self):
        from pathlib import Path
        from tempfile import TemporaryDirectory
        from ground_checkpoint import checkpoint
        from paint_masks import PaintState
        state=PaintState.start(self.geo,{k:bytes(v) for k,v in self.layers.items()})
        self.layers['ForestFloor'][17]=0
        class Editor:
            def region(_,name,rect):return bytes(self.layers[name])
        actual=list(self.auto.values())[1:]
        changed=observe(self.record,actual)
        with TemporaryDirectory(dir=Path(__file__).resolve().parents[2]/'Work/Scratch') as tmp:
            path=Path(tmp)/'paint-export.json'
            checkpoint(Editor(),[0,0,25,25],state,path,changed)
            saved=json.loads(path.read_text(encoding='utf8'))
            self.assertTrue(matches(saved['forest'],actual))
            self.assertEqual(saved['forest']['removed'],[next(iter(self.auto))])
            self.assertTrue(PaintState.restore(saved['data']).manual[17])
            with self.assertRaises(FileExistsError):
                checkpoint(Editor(),[0,0,25,25],state,path,changed)
