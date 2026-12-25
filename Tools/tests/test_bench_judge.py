"""Tools/bench_judge.py の試験。流し方：python -I Tools/tests/test_bench_judge.py（ゲームは起動しない）"""
import contextlib
import copy
import io
import json
import os
import sys
import tempfile
import unittest

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, TOOLS)
import bench_judge  # noqa: E402


def record(verdict='pass', **condition):
    base = {'scene': 'walk', 'allies': 0, 'enemies': 0, 'visuals': True, 'build': 'Development', 'engine': '5.8', 'platform': 'Windows',
            'cpu': 'C', 'gpu': 'G', 'cores': 8, 'rendering': True}
    base.update(condition)
    return {'condition': base, 'judged': True, 'verdict': verdict, 'screenWidth': 1920, 'screenHeight': 1080, 'spawnedAllies': 0, 'spawnedEnemies': 0}


class BenchJudgeTest(unittest.TestCase):
    def check(self, first, second, expect, word=''):
        result, reasons = bench_judge.judge(first, second)
        self.assertEqual(result, expect, reasons)
        self.assertIn(word, '\n'.join(reasons))

    def test_both_must_pass(self):
        self.check(record(), record(), 'pass')
        self.check(record(), record('fail'), 'fail', '2 回目')
        self.check(record('tolerable'), record(), 'fail', '1 回目')

    def test_different_conditions_are_not_judged(self):
        self.check(record(), record(scene='town'), 'not_judged', '場面')
        self.check(record(), record(gpu='other'), 'not_judged', 'GPU')
        small = record()
        small['screenWidth'] = 1280
        self.check(record(), small, 'not_judged', '画面の横')
        # 不合格の回があっても、条件が違えば合否は付けない
        self.check(record('fail'), record(engine='5.9'), 'not_judged', 'エンジンの版')

    def test_survivor_count_may_differ(self):
        self.check(record(allies=99, enemies=180), record(allies=97, enemies=171), 'pass')

    def test_missing_or_unrendered_is_never_pass(self):
        old = record()
        del old['spawnedAllies']
        self.check(old, copy.deepcopy(old), 'not_judged', '出した味方の数')
        self.check(record(rendering=False), record(rendering=False), 'not_judged', '描画なし')
        free = record()
        free.update(judged=False, verdict='not_judged', whyNotJudged='目標は決まっていない')
        self.check(free, record(), 'not_judged', '目標は決まっていない')
        self.check({}, {}, 'not_judged')

    def test_wrong_screen_size_is_not_judged(self):
        # ゲームが、画面の大きさを見て測らずに終わったときの記録（EvsBenchRun::StopIfScreenDiffers）
        stopped = {'judged': False, 'verdict': 'not_judged', 'whyNotJudged': '条件を満たさない：画面が 888×500', 'screenWidth': 888, 'screenHeight': 500,
                   'spawnedAllies': 0, 'spawnedEnemies': 0}
        self.check(stopped, dict(stopped), 'not_judged', '条件を満たさない：画面が 888×500')
        with open(os.path.join(TOOLS, 'bench.bat'), encoding='utf-8') as f:
            self.assertIn('-ResX=1920 -ResY=1080 -ForceRes ', f.read())

    def test_files_and_exit_codes(self):
        with tempfile.TemporaryDirectory() as folder:
            one, two = os.path.join(folder, '1.json'), os.path.join(folder, '2.json')

            def run():
                out = io.StringIO()
                with contextlib.redirect_stdout(out):
                    return bench_judge.main([one, two]), out.getvalue()

            self.assertEqual(run()[0], 2)
            for path in (one, two):
                with open(path, 'w', encoding='utf-8') as f:
                    json.dump(record(), f)
            self.assertEqual(run()[0], 0)
            with open(two, 'w', encoding='utf-8') as f:
                json.dump(record('fail'), f)
            code, text = run()
            self.assertEqual(code, 1)
            self.assertIn('不合格', text)
            with open(two, 'w', encoding='utf-8') as f:
                f.write('{ 壊れ')
            self.assertEqual(run()[0], 2)
            with open(two, 'w', encoding='utf-8') as f:
                f.write('[]')
            self.assertEqual(run()[0], 2)


if __name__ == '__main__':
    unittest.main()
