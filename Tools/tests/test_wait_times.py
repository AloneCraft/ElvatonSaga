"""Tools/wait_times.py の試験。流し方：python -I Tools/tests/test_wait_times.py（ゲームは起動しない。偽の起動が結果を書く）"""
import contextlib
import io
import json
import os
import sys
import tempfile
import unittest
from unittest import mock

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, TOOLS)
import wait_times  # noqa: E402


def summary(verdict):
    item = {'runs': 3, 'medianSeconds': 5.0, 'maxSeconds': 10, 'verdict': verdict}
    return {'bootSeconds': item, 'newGameSeconds': item, 'loadSeconds': item, 'verdict': verdict}


class WaitTimesTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.out = os.path.join(folder.name, 'Work', 'CombatProto')
        os.makedirs(self.out)
        patch = mock.patch.object(wait_times, 'PROJECT', folder.name)
        patch.start()
        self.addCleanup(patch.stop)

    def write(self, name, data):
        with open(os.path.join(self.out, name), 'w', encoding='utf-8') as f:
            json.dump(data, f)

    def run_main(self, argv, launcher):
        with contextlib.redirect_stdout(io.StringIO()):
            return wait_times.main(argv, launcher)

    def game(self, verdict, broken=()):
        """broken の回だけ、結果を書かずに落ちるゲーム。"""
        numbers = []

        def launch(exe, number):
            numbers.append(number)
            if number in broken:
                return 3
            run = {'bootSeconds': 5.0, 'newGameSeconds': 5.0, 'loadSeconds': 5.0, 'error': ''}
            self.write('wait_run%d.json' % number if number else 'wait_single.json', run)
            if number:
                self.write('wait_latest.json', summary(verdict))
            return 0
        return launch, numbers

    def test_three_runs_and_exit_codes(self):
        for verdict, code in (('pass', 0), ('fail', 1), ('not_judged', 2)):
            with self.subTest(verdict=verdict):
                launch, numbers = self.game(verdict)
                self.assertEqual(self.run_main([], launch), code)
                self.assertEqual(numbers, [1, 2, 3])

    def test_old_results_never_fill_a_crashed_run(self):
        for number in (1, 2, 3):
            self.write('wait_run%d.json' % number, {'bootSeconds': 1.0})
        self.write('wait_latest.json', summary('pass'))
        launch, _ = self.game('pass', broken=(3,))
        self.assertEqual(self.run_main([], launch), 2)
        launch, _ = self.game('pass', broken=(1, 2, 3))
        self.assertEqual(self.run_main([], launch), 2)
        self.assertFalse(os.path.exists(os.path.join(self.out, 'wait_latest.json')))

    def test_first_is_kept_apart(self):
        launch, numbers = self.game('pass')
        self.assertEqual(self.run_main(['first'], launch), 0)
        self.assertEqual(numbers, [0])
        self.assertTrue(os.path.exists(os.path.join(self.out, 'wait_first.json')))
        self.assertFalse(os.path.exists(os.path.join(self.out, 'wait_run1.json')))
        launch, _ = self.game('pass', broken=(0,))
        self.assertEqual(self.run_main(['first'], launch), 2)

    def test_command(self):
        args = wait_times.command('', 2, 1000.25)
        self.assertIn('-EvsBenchWait', args)
        self.assertIn('-EvsBenchWaitFrom=1000.250', args)
        self.assertIn('-EvsBenchRun=2', args)
        self.assertIn('-RenderOffscreen', args)
        self.assertNotIn('-nullrhi', args)
        self.assertIn('-ForceRes', args)
        first = wait_times.command('game.exe', 0, 1.0)
        self.assertEqual(first[0], 'game.exe')
        self.assertFalse([a for a in first if a.startswith('-EvsBenchRun')])

    def test_packaged_output_folder(self):
        expect = os.path.join('ElvatonSaga', 'Work', 'CombatProto')
        for exe in (('p', 'ElvatonSaga.exe'), ('p', 'ElvatonSaga', 'Binaries', 'Win64', 'ElvatonSaga.exe')):
            path = wait_times.output_dir(os.path.join(*exe))
            self.assertTrue(path.endswith(os.path.join('p', expect)), path)


if __name__ == '__main__':
    unittest.main()
