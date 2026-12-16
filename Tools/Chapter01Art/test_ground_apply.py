import json
import unittest

from ground_apply import apply_checked,plan
from paint_masks import PaintState


class TestRoundTrip(unittest.TestCase):
    def test_checkpoint(self):
        from pathlib import Path
        from tempfile import TemporaryDirectory
        from ground_checkpoint import trial,checkpoint
        grid=dict(size=[13,13],origin=[10,20],spacing=2)
        initial=PaintState.start(grid,dict(Riverbed=bytes([98])*169,ForestFloor=bytes([36])*169))
        class Editor:
            layers=initial.applied.copy()
            def region(self,name,rect,weights=None):
                if weights is not None:self.layers[name]=bytes(weights)
                return self.layers[name]
        rect=[1,3,13,13]
        editor=Editor()
        with TemporaryDirectory(dir=Path(__file__).resolve().parents[2]/'Work/Scratch') as tmp:
            dest=Path(tmp)/'painting.json'
            trial(editor,rect,initial,bytes(169),dest,lambda *args:None)
            self.assertEqual(editor.layers,initial.applied)
            prior=PaintState.restore(json.loads(dest.read_text(encoding='utf8'))['data'])
            self.assertGreater(sum(prior.manual),0)
            with self.assertRaises(FileExistsError):checkpoint(editor,rect,initial,dest)
            fresh={k:bytes(169) for k in editor.layers}
            new={k:bytes([72])*169 for k in editor.layers}
            result,conflicts=plan(grid,fresh,new,None,prior,True)
            self.assertFalse(conflicts)
            for k,v in result.applied.items():
                self.assertIn(0,v)
                self.assertEqual(v,bytes(prior.applied[k][i] if m else 72 for i,m in enumerate(prior.manual)))

    def test_restore_after_new_map(self):
        grid={"size":[3,1],"origin":[0,0],"spacing":2}
        empty={"ForestFloor":bytes(3)}
        forest={"ForestFloor":bytes([192,255,80])}
        initial,_=plan(grid,empty,forest,bytes(3))
        hand={"ForestFloor":bytes([192,0,220])}
        edited,_=plan(grid,hand,forest,bytes(3),initial)
        stored=PaintState.restore(json.loads(json.dumps(edited.export())))
        newer={"ForestFloor":bytes([18,53,20])}
        recovered,conflict=plan(grid,empty,newer,bytes([0,0,1]),stored,True)
        self.assertEqual(recovered.applied["ForestFloor"],bytes([18,0,220]))
        self.assertEqual(conflict,[2])
        for prior in (None,stored):
            with self.assertRaises(ValueError):
                plan(grid,hand,forest,bytes(3),prior,rebuilt=prior is not None)

    def test_changed_during_plan_and_readback(self):
        class Map:
            value=bytes(1)
            def region(self,key,rect,weights=None):
                return self.value
        editor=Map()
        target=PaintState.start({"size":[1,1]},{"Riverbed":bytes([255])})
        with self.assertRaisesRegex(RuntimeError,"計画後"):
            apply_checked(editor,(0,0,1,1),{"Riverbed":bytes([50])},target)
        with self.assertRaisesRegex(RuntimeError,"読み戻し"):
            apply_checked(editor,(0,0,1,1),{"Riverbed":bytes(1)},target)
