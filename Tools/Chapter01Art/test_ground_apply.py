import json
import unittest

from ground_apply import apply_checked,plan
from paint_masks import PaintState, plant_baseline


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
            editor.layers = prior.applied.copy()
            dest = Path(tmp)/'plant-baseline.json'
            checkpoint(editor, rect, initial, dest, plants=initial.applied, pcg_groundcover=True)
            saved = json.loads(dest.read_text(encoding='utf8'))
            edited = PaintState.restore(saved['data'])
            self.assertEqual(edited.applied, prior.applied)
            self.assertEqual(plant_baseline(edited, saved), initial.applied)
            self.assertEqual(plant_baseline(edited, {}), prior.applied)
            self.assertIs(saved['pcg_groundcover'], True)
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

    def test_restore_paint_across_existing_and_new_placement_exclusions(self):
        grid={"size":[3,1],"origin":[0,0],"spacing":2}
        empty={"Riverbed":bytes(3)}
        generated={"Riverbed":bytes([255,255,255])}
        original,_=plan(grid,empty,generated,bytes(3))
        edited,_=plan(grid,empty,generated,None,original)
        previous_excluded=bytes([1,0,0])
        current_excluded=bytes([1,1,0])
        rebuilt,conflicts=plan(grid,empty,generated,current_excluded,edited,rebuilt=True,
                               previous_excluded=previous_excluded)
        self.assertEqual(conflicts,[1])
        self.assertEqual(rebuilt.applied,edited.applied)
        _,conflicts=plan(grid,empty,generated,previous_excluded,edited,rebuilt=True,
                         previous_excluded=previous_excluded)
        self.assertEqual(conflicts,[])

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

    def test_field_meadow_mask_preserves_hand_paint_and_exclusions(self):
        from town_fields import suppress_meadow

        grid={"size":[11,1],"origin":[-1024,-2870],"spacing":2}
        generated=dict(Meadow=bytes([80])*11,Trail=bytes([0,0,12]+[0]*8),
                       Riverbed=bytes([0,0,0,14]+[0]*7))
        excluded=bytes([0,1]+[0]*9)
        field=suppress_meadow(grid,generated,excluded)
        self.assertEqual(field['Meadow'],bytes([0,80,80,80,0,0,80,80,80,80,80]))
        self.assertEqual(field['Trail'],generated['Trail'])
        self.assertEqual(field['Riverbed'],generated['Riverbed'])
        prior=PaintState.start(grid,generated)
        painted=dict(generated,Meadow=bytes([80]*4+[143]+[80]*6))
        edited,_=plan(grid,painted,field,excluded,prior)
        empty={name:bytes(11) for name in field}
        restored,conflicts=plan(grid,empty,field,excluded,edited,rebuilt=True)
        self.assertFalse(conflicts)
        self.assertEqual(restored.applied['Meadow'][4:6],bytes([143,0]))

    def test_town_fields_use_their_own_bounds_and_reservations(self):
        from pcg_groundcover import settlement_reservations
        from town_fields import field_plots, field_reservations, suppress_meadow

        dry = dict(id='North',kind='Dry',centerCm=[4300,4200],halfCm=[300,220],seed=9,rowCm=80)
        rice = dict(id='East',kind='Rice',centerCm=[5400,4200],halfCm=[220,180],seed=10)
        profile = dict(townId='TWN-000802',plots=[dry,rice])
        self.assertEqual(field_plots(profile)[0][-3:],(9,80,78))
        self.assertEqual(field_plots(profile)[1][-3:],(10,62,48))
        reserves = field_reservations(profile)
        self.assertEqual(settlement_reservations(dict(townId=profile['townId'],fieldReservations=reserves)),tuple(reserves))
        grid = dict(size=[17,1],origin=[40,42],spacing=1)
        layers = dict(Meadow=bytes([80])*17, Trail=bytes(17), Riverbed=bytes(17))
        revised = suppress_meadow(grid,layers,bytes(17),profile)
        self.assertEqual([i for i,v in enumerate(revised['Meadow']) if v==0],[1,2,3,4,5,13,14,15])
        for other in (dict(rice,id='NORTH'),dict(rice,centerCm=[4400,4200]),dict(rice,plantCm=0)):
            with self.assertRaises(ValueError):
                field_plots(dict(profile,plots=[dry,other]))
