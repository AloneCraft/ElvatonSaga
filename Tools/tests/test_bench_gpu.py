"""Tools/bench_gpu.py の試験。流し方：python -I Tools/tests/test_bench_gpu.py（ゲームは起動しない。小さな見本の CSV を読む）"""
import contextlib
import io
import json
import os
import sys
import tempfile
import unittest

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, TOOLS)
import bench_gpu  # noqa: E402

# エンジンの書き方の見本：始めの見出しは列が少なく、途中で増えた列は右に足され、終わりに正しい見出しと条件が付く。
# 1 コマ目は GPU の結果がまだ無い。DragonPass は、この道具が知らない名前。
SAMPLE = """EVENTS,FrameTime,GameThreadTime,RenderThreadTime,GPUTime,GPU/Unaccounted,GPU/ShadowDepths,GPU/Basepass,GPU/NaniteVisBuffer
,20,5,6,0,0,0,0,0
Start.. now,20,5,6,9.5,1,4,3,1
,20,5,6,9.5,1,4,3,1,0,0
,40,7,8,20,1,8,4,2,2,3
EVENTS,FrameTime,GameThreadTime,RenderThreadTime,GPUTime,GPU/Unaccounted,GPU/ShadowDepths,GPU/Basepass,GPU/NaniteVisBuffer,GPU/Translucency,GPU/DragonPass
[HasHeaderRowAtEnd],1,[EventTimestamps],0,[platform],Windows,[engineversion],5.8.4,[commandline],"" a.uproject -EvsBench, -EvsBenchGpu
"""


def summary(text=SAMPLE):
    return bench_gpu.summarize(*bench_gpu.read_csv(text))


class BenchGpuTest(unittest.TestCase):
    def test_groups_and_frames(self):
        out = summary()
        self.assertEqual((out['frames'], out['skippedFrames']), (3, 1))
        means = {key: item['meanMs'] for key, item in out['groups'].items()}
        self.assertEqual(means['shadow'], 5.333)
        self.assertEqual(means['ground_mixed'], 3.333)
        self.assertEqual(means['nanite_mixed'], 1.333)
        self.assertEqual(means['translucent'], 0.667)
        self.assertEqual(out['groups']['shadow']['p95Ms'], 8.0)
        self.assertEqual(out['threads']['frame']['meanMs'], 26.667)
        self.assertEqual(out['threads']['gameThread']['maxMs'], 7.0)
        self.assertNotIn('rhiThread', out['threads'])   # 列の無い物を 0 と書かない
        self.assertIs(out['judged'], False)
        self.assertEqual(out['csv'], {'platform': 'Windows', 'engineversion': '5.8.4'})

    def test_unknown_name_goes_to_other_and_sum_is_kept(self):
        out = summary()
        # 名前の付かない時間 1・1・1 と、知らない名前 0・0・3。
        self.assertEqual(out['groups']['other']['meanMs'], 2.0)
        self.assertEqual({item['name']: item['group'] for item in out['works']}['DragonPass'], 'other')
        self.assertAlmostEqual(sum(item['meanMs'] for item in out['groups'].values()), out['groupSum']['meanMs'], places=2)
        self.assertAlmostEqual(sum(item['meanMs'] for item in out['works']), out['groupSum']['meanMs'], places=2)
        self.assertAlmostEqual(sum(item['share'] for item in out['groups'].values()), 1.0, places=3)

    def test_sum_against_whole_gpu_time(self):
        # 全体は 9.5・9.5・20 で平均 13、内訳の合計は 9・9・20 で平均 12.67。差は 3% 足らず。
        out = summary()
        self.assertEqual(out['gpuMinusGroupSumMs'], 0.333)
        self.assertTrue(out['sumMatches'])
        # 内訳から大きな仕事が抜けたら、合わないと言う。
        lost = summary(SAMPLE.replace('GPU/ShadowDepths', 'Lost/ShadowDepths'))
        self.assertFalse(lost['sumMatches'])
        self.assertEqual(lost['missingCoreNames'], ['ShadowDepths'])
        self.assertIn('合わない', '\n'.join(bench_gpu.table(lost)))

    def test_marks_the_run_without_async_compute(self):
        self.assertIs(summary()['oneQueue'], False)
        out = summary(SAMPLE.replace('-EvsBenchGpu', '-EvsBenchGpu -DisableAsyncCompute'))
        self.assertIs(out['oneQueue'], True)
        self.assertIn('条件が違う', '\n'.join(bench_gpu.table(out)))

    def test_heaviest_frame_keeps_cpu_and_gpu_together(self):
        first = summary()['heaviestFrames'][0]
        self.assertEqual((first['frame'], first['gpuMs'], first['gameThreadMs'], first['groups']['shadow']), (3, 20.0, 7.0, 8.0))

    def test_says_that_ground_and_vegetation_are_not_separated(self):
        out = summary()
        self.assertNotIn('vegetation', out['groups'])
        text = '\n'.join(bench_gpu.table(out))
        self.assertIn('分けられない', text)
        self.assertIn('合否は付けない', text)

    def test_unusable_records(self):
        no_works = SAMPLE.replace('GPU/', 'X/')
        no_total = SAMPLE.replace('GPUTime', 'X')
        cut = SAMPLE.splitlines()
        for text in ('', no_works, no_total, '\n'.join(cut[:2]), 'a,b\n1,2\n'):
            with self.assertRaises(bench_gpu.RecordError):
                summary(text)
        # 途中で切れて終わりの見出しが無くても、始めの見出しで読める。
        broken = summary('\n'.join(cut[:3]))
        self.assertEqual(broken['frames'], 1)
        self.assertIn('途中で切れている', '\n'.join(bench_gpu.table(broken)))
        self.assertNotIn('途中で切れている', '\n'.join(bench_gpu.table(summary())))

    def test_files_and_exit_codes(self):
        with tempfile.TemporaryDirectory() as folder:
            csv, scene = os.path.join(folder, 'gpu.csv'), os.path.join(folder, 'scene.json')

            def run():
                out = io.StringIO()
                with contextlib.redirect_stdout(out):
                    return bench_gpu.main([csv, scene]), out.getvalue()

            def write_scene(record):
                with open(scene, 'w', encoding='utf-8') as f:
                    json.dump(record, f)

            self.assertEqual(run()[0], 2)
            # 測る前に止めた回：CSV は無い。止めた理由を出す。
            write_scene({'judged': False, 'whyNotJudged': '条件を満たさない：画面が 888×500'})
            code, text = run()
            self.assertEqual(code, 2)
            self.assertIn('888×500', text)
            os.remove(scene)
            with open(csv, 'w', encoding='utf-8') as f:
                f.write(SAMPLE)
            # 場面の記録が無い・条件が無いなら、ゲームは測り終えていない。残った CSV から、できたような表を作らない。
            made = os.path.join(folder, 'gpu_summary.json')
            self.assertEqual(run()[0], 2)
            write_scene({'judged': False, 'whyNotJudged': 'ワールドが無くなった'})
            code, text = run()
            self.assertEqual(code, 2)
            self.assertIn('ワールドが無くなった', text)
            self.assertFalse(os.path.exists(made))
            # CSV だけを渡したときは、場面なしで表にする。
            with contextlib.redirect_stdout(io.StringIO()) as only:
                self.assertEqual(bench_gpu.main([csv]), 0)
            self.assertIn('場面の記録なし', only.getvalue())

            done = {'condition': {'scene': 'walk', 'gpu': 'RTX', 'note': '長い説明'}, 'screenWidth': 1920, 'judged': False}
            write_scene(dict(done, whyNotJudged='川底まで歩けていない', stoppedEarly='遅すぎる'))
            text = run()[1]
            self.assertIn('川底まで歩けていない', text)
            self.assertIn('遅すぎる', text)
            write_scene(done)
            code, text = run()
            self.assertEqual(code, 0)
            self.assertIn('walk', text)
            self.assertNotIn('ゲームからの知らせ', text)
            with open(made, encoding='utf-8') as f:
                saved = json.load(f)
            self.assertEqual(saved['scene'], {'scene': 'walk', 'gpu': 'RTX', 'screenWidth': 1920})
            with open(csv, 'w', encoding='utf-8') as f:
                f.write('壊れ')
            self.assertEqual(run()[0], 2)

    def test_usual_reason_is_the_one_the_game_writes(self):
        header = os.path.join(os.path.dirname(TOOLS), 'Source', 'ElvatonSaga', 'Private', 'EvsBenchRun.h')
        with open(header, encoding='utf-8') as f:
            self.assertIn('TEXT("%s")' % bench_gpu.RECORDING_IS_HEAVY, f.read())

    def test_each_work_belongs_to_one_group(self):
        names = [name.lower() for _, _, works in bench_gpu.GROUPS for name in works]
        self.assertEqual(len(names), len(set(names)))


if __name__ == '__main__':
    unittest.main()
