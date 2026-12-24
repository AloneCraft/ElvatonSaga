"""Tools/check_source.py の「依存の向き」の試験。小さな偽の Source を Work/Scratch の下に作って確かめる。

流し方：python -I Tools/tests/test_check_source.py
"""
import os
import shutil
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.dirname(HERE)
PROJECT = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)
import check_source  # noqa: E402

SCRATCH = os.path.join(PROJECT, 'Work', 'Scratch', 'check_source_test')


def write(rel, text):
    path = os.path.join(SCRATCH, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)


class DependencyTest(unittest.TestCase):
    def setUp(self):
        shutil.rmtree(SCRATCH, ignore_errors=True)
        for module in check_source.ALLOWED:
            write('%s/Public/%sThing.h' % (module, module), '#pragma once\n')

    def tearDown(self):
        shutil.rmtree(SCRATCH, ignore_errors=True)

    def problems(self, module, text):
        write('%s/Private/Use.cpp' % module, text)
        return check_source.find_problems(SCRATCH)[0]

    def test_allowed(self):
        self.assertEqual(self.problems('ElvatonSaga', '#include "EvsMassThing.h"\n#include "ElvatonSagaThing.h"\n'), [])

    def test_reverse(self):
        found = self.problems('EvsMass', '\n#include "Sub/ElvatonSagaThing.h"\n')
        self.assertEqual(len(found), 1)
        for word in ('EvsMass', 'ElvatonSaga', 'EvsMass/Private/Use.cpp:2'):
            self.assertIn(word, found[0])

    def test_core_depends_on_nothing(self):
        self.assertEqual(len(self.problems('EvsWorldCore', '#include "EvsMassThing.h"\n')), 1)

    def test_comment_and_engine_header(self):
        self.assertEqual(self.problems('EvsMass', '// #include "ElvatonSagaThing.h"\n#include "CoreMinimal.h"\n'), [])

    def test_same_name_in_own_module(self):
        write('EvsMass/Public/ElvatonSagaThing.h', '#pragma once\n')
        self.assertEqual(self.problems('EvsMass', '#include "ElvatonSagaThing.h"\n'), [])

    def test_real_source(self):
        self.assertEqual(check_source.main([os.path.join(PROJECT, 'Source')]), 0)


if __name__ == '__main__':
    unittest.main()
