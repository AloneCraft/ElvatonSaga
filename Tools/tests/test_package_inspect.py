"""Tools/package_inspect.py の試験。小さな偽の配布物を Work/Scratch の下に作って確かめる。

流し方：python -I Tools/tests/test_package_inspect.py
エディター・ビルドは使わない。作った偽の置き場は、終わると消す。
"""
import contextlib
import io
import json
import os
import shutil
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.dirname(HERE)
PROJECT = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)
import package_inspect  # noqa: E402

SCRATCH = os.path.join(PROJECT, 'Work', 'Scratch', 'package_inspect_test')


def write(path, data=b'x'):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data if isinstance(data, bytes) else data.encode('utf-8'))


def run(*argv):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        code = package_inspect.main(list(argv))
    return code, out.getvalue()


class PackageInspectTest(unittest.TestCase):
    def setUp(self):
        shutil.rmtree(SCRATCH, ignore_errors=True)
        self.project = os.path.join(SCRATCH, 'project')
        self.engine = os.path.join(SCRATCH, 'engine')
        self.pkg = os.path.join(SCRATCH, 'Package', 'Windows')
        self.out = os.path.join(SCRATCH, 'out')
        # 偽のプロジェクトの GameData（配布物と同じ中身が要る）
        self.gd = {n: '{"name": "%s"}' % n for n in package_inspect.CORE_GAMEDATA}
        self.gd['audio.json'] = '{"name": "audio"}'
        for name, text in self.gd.items():
            write(os.path.join(self.project, 'GameData', name), text)
        write(os.path.join(self.engine, 'Engine', 'Build', 'Build.version'),
              json.dumps({'MajorVersion': 5, 'MinorVersion': 8, 'PatchVersion': 4, 'Changelist': 1, 'BranchName': '++UE5+Release-5.8'}))
        # 揃っている配布物
        write(os.path.join(self.pkg, 'ElvatonSaga.exe'))
        write(os.path.join(self.pkg, 'ElvatonSaga', 'Binaries', 'Win64', 'ElvatonSaga.exe'))
        paks = os.path.join(self.pkg, 'ElvatonSaga', 'Content', 'Paks')
        write(os.path.join(paks, 'ElvatonSaga-Windows.pak'))
        write(os.path.join(paks, 'ElvatonSaga-Windows.utoc'))
        write(os.path.join(paks, 'ElvatonSaga-Windows.ucas'))
        for name, text in self.gd.items():
            write(os.path.join(self.pkg, 'ElvatonSaga', 'GameData', name), text)
        write(os.path.join(self.pkg, 'Engine', 'Saved', 'Config', 'Windows', 'Manifest.ini'))
        write(os.path.join(self.pkg, 'Engine', 'Content', 'Slate', 'a.cur'))

    def tearDown(self):
        shutil.rmtree(SCRATCH, ignore_errors=True)

    def inspect(self, *extra, out=None):
        argv = ['inspect', os.path.dirname(self.pkg), '--project-root', self.project, '--engine-root', self.engine]
        if out:
            argv += ['--out', out]
        return run(*(argv + list(extra)))

    # --- 揃っている ---
    def test_complete_package_passes(self):
        code, text = self.inspect()
        self.assertEqual(code, 0, text)
        self.assertIn('合格', text)

    def test_accepts_windows_folder_directly(self):
        code, text = run('inspect', self.pkg, '--project-root', self.project, '--engine-root', self.engine)
        self.assertEqual(code, 0, text)

    # --- zip にまとめる（利用者の決定 2026-12-06）---
    def test_zip_holds_package_under_top_folder_and_is_stable(self):
        import zipfile
        first = os.path.join(self.out, 'a.zip')
        second = os.path.join(self.out, 'b.zip')
        code, text = run('zip', os.path.dirname(self.pkg), '--out', first, '--project-root', self.project)
        self.assertEqual(code, 0, text)
        with zipfile.ZipFile(first) as z:
            names = z.namelist()
            self.assertIn('ElvatonSaga/ElvatonSaga.exe', names)
            self.assertIn('ElvatonSaga/ElvatonSaga/GameData/items.json', names)
            self.assertEqual(z.read('ElvatonSaga/ElvatonSaga/GameData/items.json').decode('utf-8'), self.gd['items.json'])
            self.assertTrue(all(n.startswith('ElvatonSaga/') for n in names))
        code, text = run('zip', os.path.dirname(self.pkg), '--out', second, '--project-root', self.project)
        self.assertEqual(code, 0, text)
        with open(first, 'rb') as a, open(second, 'rb') as b:
            self.assertEqual(a.read(), b.read(), '同じ中身なら同じ zip')

    def test_zip_refuses_failed_package(self):
        os.remove(os.path.join(self.pkg, 'ElvatonSaga', 'GameData', 'items.json'))
        out = os.path.join(self.out, 'bad.zip')
        code, text = run('zip', os.path.dirname(self.pkg), '--out', out, '--project-root', self.project)
        self.assertEqual(code, 1, text)
        self.assertIn('zip は作りません', text)
        self.assertFalse(os.path.exists(out))

    def test_original_rom_data_only_warns(self):
        write(os.path.join(self.pkg, 'ElvatonSaga', 'GameData', 'original', 'rom_units.json'), '{}')
        code, text = self.inspect()
        self.assertEqual(code, 0, text)
        self.assertIn('原作の ROM から作ったデータが 1 個', text)
        self.assertIn('警告', text)

    # --- 欠けている ---
    def test_missing_files_are_named(self):
        cases = [
            (os.path.join('ElvatonSaga.exe'), 'ElvatonSaga.exe'),
            (os.path.join('ElvatonSaga', 'Binaries', 'Win64', 'ElvatonSaga.exe'), 'Binaries/Win64'),
            (os.path.join('ElvatonSaga', 'Content', 'Paks', 'ElvatonSaga-Windows.pak'), '.pak'),
            (os.path.join('ElvatonSaga', 'Content', 'Paks', 'ElvatonSaga-Windows.ucas'), 'の .ucas'),
            (os.path.join('ElvatonSaga', 'GameData', 'items.json'), 'GameData/items.json'),
            (os.path.join('ElvatonSaga', 'GameData', 'audio.json'), 'GameData/audio.json'),
        ]
        for rel, expect in cases:
            with self.subTest(rel=rel):
                self.setUp()
                os.remove(os.path.join(self.pkg, rel))
                code, text = self.inspect()
                self.assertEqual(code, 1, text)
                self.assertIn(expect, text)

    def test_unreadable_and_stale_gamedata_fail(self):
        write(os.path.join(self.pkg, 'ElvatonSaga', 'GameData', 'items.json'), '{broken')
        code, text = self.inspect()
        self.assertEqual(code, 1)
        self.assertIn('読めません', text)
        self.setUp()
        write(os.path.join(self.pkg, 'ElvatonSaga', 'GameData', 'items.json'), '{"name": "old"}')
        code, text = self.inspect()
        self.assertEqual(code, 1)
        self.assertIn('GameData/items.json', text)

    def test_missing_exe_root_is_error(self):
        code, text = run('inspect', os.path.join(SCRATCH, 'nothing'))
        self.assertEqual(code, 1)

    # --- 混ざっている ---
    def test_forbidden_files_are_named(self):
        cases = {
            'ElvatonSaga/Saved/SaveGames/slot1.json': 'Saved',
            'ElvatonSaga/Saved/Logs/ElvatonSaga.log': 'ElvatonSaga/Saved/Logs',
            'Work/Package/x.bin': 'Work/Package/x.bin',
            'ElvatonSaga/Tests/a.bin': 'Tests',
            'ElvatonSaga/Content/playtest_EvsSettings.json': 'playtest_EvsSettings.json',
            'ElvatonSaga/Binaries/Win64/crash.dmp': 'crash.dmp',
            'ElvatonSaga/UECommandLine.txt': '-EvsAutoShot',
            'run.bat': '-EvsPlayTest',
            'ElvatonSaga/Source/a.cpp': 'a.cpp',
        }
        contents = {'ElvatonSaga/UECommandLine.txt': '../../../ElvatonSaga.uproject -EvsAutoShot', 'run.bat': 'start ElvatonSaga.exe -EvsPlayTest=1'}
        for rel, expect in cases.items():
            with self.subTest(rel=rel):
                self.setUp()
                write(os.path.join(self.pkg, *rel.split('/')), contents.get(rel, 'x'))
                code, text = self.inspect()
                self.assertEqual(code, 1, text)
                self.assertIn(expect, text)

    def test_pdb_warns_in_development_and_fails_in_shipping(self):
        write(os.path.join(self.pkg, 'ElvatonSaga', 'Binaries', 'Win64', 'ElvatonSaga.pdb'))
        code, text = self.inspect()
        self.assertEqual(code, 0, text)
        self.assertIn('警告：.pdb', text)
        self.use_shipping_layout()
        code, text = self.inspect('--config', 'Shipping')
        self.assertEqual(code, 1)
        self.assertIn('.pdb（デバッグ用の記録）が入っています：ElvatonSaga/Binaries/Win64/ElvatonSaga.pdb', text)
        self.assertNotIn('必須のファイルがありません', text)

    # --- 出荷用の構成（Shipping）---
    def use_shipping_layout(self):
        """開発用の並びの偽の配布物を、出荷用の並び（本体が ElvatonSaga-Win64-Shipping.exe）にする。"""
        binaries = os.path.join(self.pkg, 'ElvatonSaga', 'Binaries', 'Win64')
        os.replace(os.path.join(binaries, 'ElvatonSaga.exe'), os.path.join(binaries, 'ElvatonSaga-Win64-Shipping.exe'))

    def test_shipping_package_passes_with_shipping_exe_name(self):
        self.use_shipping_layout()
        code, text = self.inspect('--config', 'Shipping')
        self.assertEqual(code, 0, text)
        self.assertIn('構成 Shipping', text)
        # 開発用の構成として見ると、開発用の本体がないので失敗する
        code, text = self.inspect()
        self.assertEqual(code, 1, text)
        self.assertIn('Binaries/Win64/ElvatonSaga.exe', text)

    def test_shipping_requires_shipping_exe_not_development_exe(self):
        code, text = self.inspect('--config', 'Shipping')
        self.assertEqual(code, 1, text)
        self.assertIn('ElvatonSaga-Win64-Shipping.exe', text)

    def test_shipping_fails_when_dev_flag_name_remains_in_exe(self):
        self.use_shipping_layout()
        exe = os.path.join(self.pkg, 'ElvatonSaga', 'Binaries', 'Win64', 'ElvatonSaga-Win64-Shipping.exe')
        for label, data in (('ASCII', b'MZ\x00 evsautoshot \x00'), ('UTF-16', b'MZ\x00' + 'EvsPlayTest'.encode('utf-16-le') + b'\x00\x00'),
                            ('root exe', None)):
            with self.subTest(label=label):
                self.setUp()
                self.use_shipping_layout()
                if data is None:
                    write(os.path.join(self.pkg, 'ElvatonSaga.exe'), b'-x ' + 'EvsBench'.encode('utf-16-le'))
                    expect = 'EvsBench'
                else:
                    write(exe, data)
                    expect = 'ElvatonSaga-Win64-Shipping.exe'
                code, text = self.inspect('--config', 'Shipping')
                self.assertEqual(code, 1, text)
                self.assertIn('開発用の起動引数の名前が残っています', text)
                self.assertIn(expect, text)

    def test_development_does_not_scan_exe_for_dev_flag_names(self):
        write(os.path.join(self.pkg, 'ElvatonSaga', 'Binaries', 'Win64', 'ElvatonSaga.exe'), b'EvsAutoShot')
        code, text = self.inspect()
        self.assertEqual(code, 0, text)

    def test_shipping_zip_needs_shipping_layout(self):
        out = os.path.join(self.out, 'ship.zip')
        code, text = run('zip', os.path.dirname(self.pkg), '--out', out, '--project-root', self.project, '--config', 'Shipping')
        self.assertEqual(code, 1, text)
        self.assertFalse(os.path.exists(out))
        self.use_shipping_layout()
        code, text = run('zip', os.path.dirname(self.pkg), '--out', out, '--project-root', self.project, '--config', 'Shipping')
        self.assertEqual(code, 0, text)
        self.assertTrue(os.path.exists(out))

    def test_engine_batch_file_without_dev_flag_is_fine(self):
        write(os.path.join(self.pkg, 'Engine', 'Extras', 'Open.bat'), '@echo off\nstart viewer.html')
        code, text = self.inspect()
        self.assertEqual(code, 0, text)

    # --- 一覧と比較 ---
    def test_manifest_is_stable_and_diff_finds_changes(self):
        a, b = os.path.join(self.out, 'a.json'), os.path.join(self.out, 'b.json')
        self.assertEqual(self.inspect(out=a)[0], 0)
        self.assertEqual(self.inspect(out=b)[0], 0)
        with open(a, encoding='utf-8') as f:
            ma = json.load(f)
        with open(b, encoding='utf-8') as f:
            mb = json.load(f)
        self.assertEqual(ma['identity'], mb['identity'])
        self.assertEqual(ma['identity']['engine_version'], '5.8.4-1+++UE5+Release-5.8')
        self.assertIn('created_at', ma['volatile'])
        self.assertNotIn('created_at', ma['identity'])
        entry = next(f for f in ma['identity']['files'] if f['path'] == 'ElvatonSaga.exe')
        self.assertEqual(len(entry['sha256']), 64)
        code, text = run('diff', a, b)
        self.assertEqual(code, 0, text)
        # 1 つ変え、1 つ足し、1 つ消す
        write(os.path.join(self.pkg, 'ElvatonSaga.exe'), 'changed')
        write(os.path.join(self.pkg, 'Engine', 'Content', 'new.bin'))
        os.remove(os.path.join(self.pkg, 'Engine', 'Content', 'Slate', 'a.cur'))
        c = os.path.join(self.out, 'c.json')
        self.assertEqual(self.inspect(out=c)[0], 0)
        code, text = run('diff', a, c)
        self.assertEqual(code, 1)
        self.assertIn('中身が違います：ElvatonSaga.exe', text)
        self.assertIn('Aにありません：Engine/Content/new.bin', text)
        self.assertIn('Bにありません：Engine/Content/Slate/a.cur', text)

    def test_diff_reports_config_difference_and_bad_input(self):
        a, b = os.path.join(self.out, 'a.json'), os.path.join(self.out, 'b.json')
        self.inspect(out=a)
        self.inspect('--config', 'Shipping', out=b)
        code, text = run('diff', a, b)
        self.assertEqual(code, 1)
        self.assertIn('config', text)
        self.assertEqual(run('diff', a, os.path.join(self.out, 'none.json'))[0], 2)

    def test_manifest_file_inside_package_is_not_listed(self):
        out = os.path.join(self.pkg, 'manifest.json')
        self.assertEqual(self.inspect(out=out)[0], 0)
        with open(out, encoding='utf-8') as f:
            paths = [x['path'] for x in json.load(f)['identity']['files']]
        self.assertNotIn('manifest.json', paths)


if __name__ == '__main__':
    unittest.main()
