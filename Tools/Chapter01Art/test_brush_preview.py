import json
from pathlib import Path
from random import Random
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest import TestCase
from unittest.mock import patch

import brush_preview
from brush_preview import Session
from paint_details import Occupied,build,painted
from paint_masks import PaintState,pack


def brush(values,geometry,cx,cy,radius,layer,amount):
    w,h=geometry['size']
    out=bytearray(values[layer])
    for k in range(w*h):
        j,i=divmod(k,w)
        if (i-cx)**2+(j-cy)**2<=radius**2:out[k]=amount
    return dict(values,**{layer:bytes(out)})


class TestBrush(TestCase):
    def test_river_preview_includes_rotated_shore_and_skips_far_edits(self):
        from river_reach import RiverReach
        reach=RiverReach('B',(-947,-3010),45,8,6)
        for layer in ('BankGrowth','Riverbed','Trail','RiverMoisture'):
            for x,y,affected in ((10,10,True),(11,15,True),(32,28,False)):
                changed=brush(self.weights,self.geo,x,y,0,layer,255)
                self.assertEqual(brush_preview.river_changed(self.geo,reach,self.weights,changed),affected)
                self.assertEqual(brush_preview.river_changed(self.geo,reach,changed,self.weights),affected)
        self.assertFalse(brush_preview.river_changed(self.geo,reach,self.weights,self.weights))

    def setUp(self):
        self.geo=dict(size=[33,29],origin=[-967,-3030],spacing=2)
        self.weights={k:bytes(33*29) for k in ('ForestFloor','Meadow','Trail','BankGrowth','Riverbed','RiverMoisture')}
        self.base=PaintState.start(self.geo,self.weights)
        self.excluded=bytes(33*29)
        self.session=Session(self.base,self.excluded,Occupied())
        self.applied=[]

    def run_stroke(self,current):
        def apply(points,patch):
            self.applied.append(patch)
            self.assertEqual(points,build(painted(self.base.refresh(self.geo,current,self.weights)[0],self.base),self.excluded))
        self.assertIsNone(self.session.sample(current,apply))
        self.session.sample(current,apply)
        self.assertEqual(self.session.state.applied,current)

    def test_cross_tile_and_undo(self):
        forest=brush(self.weights,self.geo,8,8,5,'ForestFloor',255)
        self.run_stroke(forest)
        prior=self.session.points
        self.assertEqual(set(prior),{(0,0),(1,0),(0,1),(1,1)})
        bed=brush(forest,self.geo,25,21,4,'Riverbed',255)
        self.run_stroke(bed)
        for block,points in prior.items():
            self.assertIs(self.session.points[block],points)
        self.assertTrue(all(p[0]=='HovsBeachRock' for pts in self.applied[-1].following.values() for p in pts))
        self.run_stroke(forest)
        self.assertEqual(prior,self.session.points)
        self.run_stroke(self.weights)
        self.assertEqual(self.session.points,{})

    def test_occupancy_and_road(self):
        river=brush(self.weights,self.geo,16,16,6,'Riverbed',255)
        self.run_stroke(river)
        locations=[(x,y) for pts in self.session.points.values() for _,x,y,*_ in pts]
        self.assertGreater(len(locations),20)
        self.assertFalse(build(self.session.state,self.excluded,Occupied(locations)))
        self.assertFalse(build(self.session.state,bytes([1])*len(self.excluded)))
        self.run_stroke(brush(river,self.geo,16,16,6,'Trail',255))
        self.assertFalse(self.session.points)

    def test_interrupted_paint_and_failure(self):
        river=brush(self.weights,self.geo,4,4,3,'Riverbed',255)
        def fail(*args):raise RuntimeError('地形の取得に失敗')
        for frame in [river,self.weights,river]:self.assertIsNone(self.session.sample(frame,fail))
        with self.assertRaises(RuntimeError):self.session.sample(river,fail)
        self.assertEqual(self.session.state,self.base)
        self.assertFalse(self.session.points)

    def test_refresh_can_run_the_slate_tick_without_recursive_refresh(self):
        slate=SimpleNamespace(register_slate_post_tick_callback=lambda tick:tick,
                              unregister_slate_post_tick_callback=lambda handle:None)
        outcomes=[]

        def refresh():
            outcomes.append('refresh')
            if len(outcomes)==1:
                brush_preview._handle(0.)

        def close():
            outcomes.append('close')

        with patch.dict('sys.modules',{'unreal':slate}), patch.object(
            brush_preview,'attach',return_value=(self.session,refresh,close)
        ):
            brush_preview.start()
            try:
                brush_preview._handle(0.)
            finally:
                brush_preview.stop()
        self.assertEqual(outcomes,['refresh','close'])

    def test_partial_matches_complete(self):
        current=self.weights
        random=Random(771)
        for _ in range(40):
            current=brush(current,self.geo,random.randrange(33),random.randrange(29),random.randint(1,5),
                          random.choice(('Trail','Riverbed','RiverMoisture','ForestFloor')),random.choice((0,125,255)))
            self.run_stroke(current)
            self.assertEqual(self.session.points,build(self.session.state,self.excluded))
        self.assertGreater(len(self.applied),5)

    def test_paint_only_moisture(self):
        start=brush(self.weights,self.geo,8,8,6,'Riverbed',255)
        state=PaintState.start(self.geo,start)
        session=Session(state,self.excluded,Occupied())
        observed=brush(start,self.geo,8,8,5,'RiverMoisture',255)
        for _ in range(2):session.sample(observed,lambda *args:self.fail('湿りだけで石が増えた'))
        self.assertFalse(session.points)

    def test_watch_paint_delivers_stable_changes_without_brush_objects(self):
        session=Session(self.base,self.excluded,Occupied(),watch_paint=True)
        road=brush(self.weights,self.geo,8,8,5,'Trail',255)
        seen=[]
        def apply(points,patch):
            self.assertFalse(points)
            self.assertFalse(patch.changed)
            seen.append(session.pending)
        self.assertIsNone(session.sample(road,apply))
        self.assertFalse(seen)
        session.sample(road,apply)
        self.assertEqual(session.state.applied,road)
        self.assertIsNone(session.sample(self.weights,apply))
        session.sample(self.weights,apply)
        self.assertEqual(seen,[road,self.weights])

    def test_save_and_rebuild(self):
        from paint_masks import unpack
        from ground_checkpoint import checkpoint
        current=brush(self.weights,self.geo,12,14,5,'ForestFloor',255)
        self.run_stroke(current)
        class Reader:
            def region(_,key,rect):return current[key]
        with TemporaryDirectory(dir=Path(__file__).resolve().parents[2]/'Work/Scratch') as folder:
            out=Path(folder)/'record.json'
            checkpoint(Reader(),[0,0,33,29],self.base,out,None,pack(self.excluded),pack(self.base.manual))
            data=json.loads(out.read_text(encoding='utf8'))
            state=PaintState.restore(data['data'])
            detail=painted(state,enabled=unpack(data['brush_cells']))
            self.assertTrue(self.session.points)
            self.assertEqual(build(detail,unpack(data['brush_exclude'])),self.session.points)

    def test_brush_masks_recover_chapter_exclusions_for_an_older_record(self):
        root=Path(__file__).resolve().parents[2]
        registry=root/'Tools/Chapter01Art/Registration'
        saved=json.loads((registry/'W1PaintState.json').read_text(encoding='utf-8'))
        saved.pop('brush_exclude',None)
        saved.pop('brush_cells',None)
        state=PaintState.restore(saved['data'])
        excluded,enabled=brush_preview.brush_masks(root,registry,saved,state)
        self.assertTrue(any(excluded))
        self.assertEqual(enabled,bytes(len(state.manual)))
        saved.update(brush_exclude=pack(excluded),brush_cells=pack(enabled))
        self.assertEqual(brush_preview.brush_masks(root,registry,saved,state),(excluded,enabled))

    def test_save_refuses_to_advance_record_when_unreal_save_fails(self):
        current=brush(self.weights,self.geo,12,14,5,'ForestFloor',255)
        world=SimpleNamespace(get_name=lambda:'L_EvsWorld_W1')
        class Landscape:
            def get_actor_label(self):return 'Landscape'
            def actor_has_tag(self, _):return False

        unreal=SimpleNamespace(
            UnrealEditorSubsystem=1, EditorActorSubsystem=2, LevelEditorSubsystem=3,
            Landscape=Landscape, log=lambda _:None,
            SystemLibrary=SimpleNamespace(get_command_line=lambda:''),
        )
        with TemporaryDirectory(dir=Path(__file__).resolve().parents[2]/'Work/Scratch') as folder:
            lab=Path(folder)
            state=lab/'chapter-state.json'
            original=json.dumps(dict(
                rect=[0,0,33,29],data=self.base.export(),brush_cells=pack(self.base.manual),
                brush_exclude=pack(self.excluded),river_margin=True,river_driftwood=True,
                river_debris_profile={'spacingM':4,'seed':13021},
            ))
            state.write_text(original,encoding='utf8')
            world_file=lab/'Content/Evs/Maps/L_EvsWorld_W1.umap'
            world_file.parent.mkdir(parents=True)
            world_file.write_bytes(b'previous world')
            editor=SimpleNamespace(save_current_level=lambda:False)
            unreal.get_editor_subsystem={
                1:SimpleNamespace(get_editor_world=lambda:world,get_game_world=lambda:None),
                2:SimpleNamespace(get_all_level_actors=lambda:[Landscape()]),
                3:editor,
            }.__getitem__
            reader=SimpleNamespace(region=lambda key,rect:current[key])
            with (patch.dict('sys.modules',{'unreal':unreal}),
                  patch.object(brush_preview,'preview_lab',return_value=lab),
                  patch('ground_editor.GroundEditor',return_value=reader),
                  patch('river_margin.verify') as verify_margin,
                  patch('river_margin.points',return_value=()),
                  patch('brush_tiles.update')):
                with self.assertRaisesRegex(RuntimeError,'地図を保存できません'):
                    brush_preview.save()
                self.assertEqual(state.read_text(encoding='utf8'),original)
                editor.save_current_level=lambda:world_file.write_bytes(b'painted world')>0
                backup=brush_preview.save()
            self.assertEqual((backup/world_file.name).read_bytes(),b'previous world')
            self.assertEqual((backup/state.name).read_text(encoding='utf8'),original)
            saved=json.loads(state.read_text())
            self.assertEqual(PaintState.restore(saved['data']).applied,current)
            self.assertTrue(saved['river_driftwood'])
            self.assertEqual(saved['river_debris_profile'],json.loads(original)['river_debris_profile'])
            self.assertEqual(verify_margin.call_args.kwargs,
                             {'with_driftwood':True,'debris_profile':saved['river_debris_profile']})
