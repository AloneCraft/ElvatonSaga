"""Tools/package_inspect.py の試験。小さな偽の配布物を Work/Scratch の下に作って確かめる。

流し方：python -I Tools/tests/test_package_inspect.py
エディター・ビルドは使わない。作った偽の置き場は、終わると消す。
"""
import contextlib
import hashlib
import io
import json
import os
import re
import shutil
import sys
import unittest
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.dirname(HERE)
PROJECT = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)
import package_inspect  # noqa: E402

os.environ.pop(package_inspect.EVSGAME_ENV, None)  # 手元の設定で結果が変わらないようにする

LICENSE_TEXT = 'SIL OPEN FONT LICENSE Version 1.1\n（試験のための偽物）\nPERMISSION & CONDITIONS\n'
FONT_REL = os.path.join('ElvatonSaga', package_inspect.FONT_DIR)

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
        # 同梱の文書と窓の書体の元
        write(os.path.join(self.project, 'Config', 'DefaultGame.ini'), '[/Script/EngineSettings.GeneralProjectSettings]\nProjectVersion=0.2.0\n')
        self.docs = {
            package_inspect.DOC_HOWTO: '始め方',
            package_inspect.DOC_HISTORY: '■ 版 0.2.0\n・足した\n\n■ 版 0.1.0（最初の版）\n',
            package_inspect.DOC_CREDITS: '書体',
        }
        for name, text in self.docs.items():
            write(os.path.join(self.project, package_inspect.DOC_SOURCE_DIR, name), text)
        self.fonts = os.path.join(self.project, package_inspect.FONT_DIR)
        write(os.path.join(self.fonts, package_inspect.FONT_FILE), b'font')
        write(os.path.join(self.fonts, package_inspect.FONT_LICENSE), LICENSE_TEXT)
        write(os.path.join(self.fonts, 'EvsGame-Regular.ttf'), b'evsgame')
        write(os.path.join(self.fonts, 'hiragana_sample.jpg'), b'sample')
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
        for name, text in self.docs.items():
            write(os.path.join(self.pkg, name), text)
        write(os.path.join(self.pkg, FONT_REL, package_inspect.FONT_FILE), b'font')
        write(os.path.join(self.pkg, FONT_REL, package_inspect.FONT_LICENSE), LICENSE_TEXT)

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
        for word in ('文書', '更新履歴', '書体', '上限'):
            self.assertNotIn(word, text)

    def test_accepts_windows_folder_directly(self):
        code, text = run('inspect', self.pkg, '--project-root', self.project, '--engine-root', self.engine)
        self.assertEqual(code, 0, text)

    # --- zip にまとめる（利用者の決定 2026-12-06）---
    def test_zip_holds_package_under_top_folder_and_is_stable(self):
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

    def test_original_rom_data_fails(self):
        # 元の置き場所でも、GameData の直下へ写した場合でも見つける（DEC-455）。
        for parts in (('original', 'rom_units.json'), ('rom_items.json',)):
            path = os.path.join(self.pkg, 'ElvatonSaga', 'GameData', *parts)
            write(path, '{}')
            code, text = self.inspect()
            self.assertEqual(code, 1, text)
            self.assertIn('原作の ROM から作ったデータが 1 個', text)
            os.remove(path)
        code, text = self.inspect()
        self.assertEqual(code, 0, text)
        self.assertNotIn('原作の ROM から作ったデータ', text)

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
            'ElvatonSaga/Content/bench_EvsSettings.json': 'bench_EvsSettings.json',
            'ElvatonSaga/Content/bench_slot1.json': 'bench_slot1.json',
            'ElvatonSaga/Binaries/Win64/crash.dmp': 'crash.dmp',
            'ElvatonSaga/UECommandLine.txt': '-EvsAutoShot',
            'run.bat': '-EvsPlayTest',
            'long.bat': '-EvsPlayTestMinutes',
            'bench.bat': '-EvsBenchScene',
            'wait.bat': '-EvsBenchWait',
            'ElvatonSaga/Source/a.cpp': 'a.cpp',
        }
        contents = {'ElvatonSaga/UECommandLine.txt': '../../../ElvatonSaga.uproject -EvsAutoShot', 'run.bat': 'start ElvatonSaga.exe -EvsPlayTest=1',
                    'long.bat': 'ElvatonSaga.exe -EvsPlayTestMinutes=120', 'bench.bat': 'ElvatonSaga.exe -EvsBenchScene=walk', 'wait.bat': 'ElvatonSaga.exe -EvsBenchWait'}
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

    # --- 同梱の文書（21.01.03・21.04.03・21.05.03）---
    def add_files(self, *extra):
        return run('add-files', os.path.dirname(self.pkg), '--project-root', self.project, *extra)

    def assert_shipping_fails_and_development_warns(self, expect):
        """足りない物は、開発用では警告、出荷用では失敗。"""
        code, text = self.inspect()
        self.assertEqual(code, 0, text)
        self.assertRegex(text, '警告：.*' + re.escape(expect))
        self.use_shipping_layout()
        code, text = self.inspect('--config', 'Shipping')
        self.assertEqual(code, 1, text)
        self.assertRegex(text, '失敗：.*' + re.escape(expect))

    def test_missing_or_empty_document(self):
        for name in package_inspect.PACKAGE_DOCS:
            for empty in (False, True):
                with self.subTest(name=name, empty=empty):
                    self.setUp()
                    path = os.path.join(self.pkg, name)
                    if empty:
                        write(path, b'')
                    else:
                        os.remove(path)
                    self.assert_shipping_fails_and_development_warns('同梱の文書がありません：%s' % name)

    def test_stale_or_unreadable_document(self):
        write(os.path.join(self.pkg, package_inspect.DOC_HOWTO), '古い説明')
        self.assert_shipping_fails_and_development_warns('同梱の文書がプロジェクトの Distribution/%s と違います' % package_inspect.DOC_HOWTO)
        self.setUp()
        write(os.path.join(self.pkg, package_inspect.DOC_HOWTO), '始め方'.encode('cp932'))
        self.assert_shipping_fails_and_development_warns('UTF-8 として読めません：%s' % package_inspect.DOC_HOWTO)

    def test_history_needs_section_of_current_version(self):
        # 本文に版の数字があっても、節の見出しでなければ数えない。0.2.0 と 0.2.0.1・10.2.0 も取り違えない。
        for text in ('■ 版 0.1.0\n0.2.0 はまだ\n', '■ 版 0.2.0.1\n', '■ 版 10.2.0\n'):
            with self.subTest(text=text):
                self.setUp()
                for folder in (self.pkg, os.path.join(self.project, package_inspect.DOC_SOURCE_DIR)):
                    write(os.path.join(folder, package_inspect.DOC_HISTORY), text)
                self.assert_shipping_fails_and_development_warns('更新履歴に、いまの版の節がありません：版 0.2.0')

    def test_unknown_project_version_is_reported(self):
        os.remove(os.path.join(self.project, 'Config', 'DefaultGame.ini'))
        self.assert_shipping_fails_and_development_warns('更新履歴と照らせません')

    def test_unconfirmed_credit_only_warns(self):
        for folder in (self.pkg, os.path.join(self.project, package_inspect.DOC_SOURCE_DIR)):
            write(os.path.join(folder, package_inspect.DOC_CREDITS), '「未確認」は、まだ確かめていない欄。\n入手元：未確認\n表記：未確認\n')
        self.use_shipping_layout()
        code, text = self.inspect('--config', 'Shipping')
        self.assertEqual(code, 0, text)
        self.assertIn('未確認の欄が 2 か所', text)

    # --- 窓の書体と使用許諾の文（DEC-354・389）---
    def test_missing_font_and_license(self):
        cases = [
            (package_inspect.FONT_FILE, None, '窓の書体がありません'),
            (package_inspect.FONT_FILE, b'', '窓の書体がありません'),
            (package_inspect.FONT_LICENSE, None, '書体の使用許諾の文がありません'),
            (package_inspect.FONT_LICENSE, b' \n', '書体の使用許諾の文がありません'),
            (package_inspect.FONT_LICENSE, b'This Font Software is licensed under the SIL Open Font License, Version 1.1.', '全文に見えません'),
        ]
        for name, data, expect in cases:
            with self.subTest(name=name, data=data):
                self.setUp()
                path = os.path.join(self.pkg, FONT_REL, name)
                if data is None:
                    os.remove(path)
                else:
                    write(path, data)
                self.assert_shipping_fails_and_development_warns(expect)

    def test_font_sample_image_fails(self):
        write(os.path.join(self.pkg, FONT_REL, 'hiragana_sample.jpg'))
        code, text = self.inspect()
        self.assertEqual(code, 1, text)
        self.assertIn('見本の絵が混ざっています：ElvatonSaga/ExternalFonts/hiragana_sample.jpg', text)

    def test_evsgame_font_needs_permission(self):
        write(os.path.join(self.pkg, FONT_REL, 'EvsGame-Regular.ttf'))
        code, text = self.inspect()
        self.assertEqual(code, 1, text)
        self.assertIn('許していないのに入っています：ElvatonSaga/ExternalFonts/EvsGame-Regular.ttf', text)
        code, text = self.inspect('--allow-evsgame-font')
        self.assertEqual(code, 0, text)
        self.assertIn('権利の確認が要る', text)
        os.environ[package_inspect.EVSGAME_ENV] = '1'
        try:
            code, text = self.inspect()
        finally:
            del os.environ[package_inspect.EVSGAME_ENV]
        self.assertEqual(code, 0, text)

    # --- 文書と書体を写す（add-files）---
    def test_add_files_copies_documents_and_font_but_not_rom_font(self):
        for name in package_inspect.PACKAGE_DOCS:
            os.remove(os.path.join(self.pkg, name))
        shutil.rmtree(os.path.join(self.pkg, FONT_REL))
        code, text = self.add_files()
        self.assertEqual(code, 0, text)
        self.assertEqual(sorted(os.listdir(os.path.join(self.pkg, FONT_REL))), sorted([package_inspect.FONT_FILE, package_inspect.FONT_LICENSE]))
        self.use_shipping_layout()
        code, text = self.inspect('--config', 'Shipping')
        self.assertEqual(code, 0, text)
        # zip にも入る
        out = os.path.join(self.out, 'a.zip')
        code, text = run('zip', os.path.dirname(self.pkg), '--out', out, '--project-root', self.project, '--config', 'Shipping')
        self.assertEqual(code, 0, text)
        with zipfile.ZipFile(out) as z:
            names = z.namelist()
        for name in package_inspect.PACKAGE_DOCS:
            self.assertIn('ElvatonSaga/' + name, names)
        self.assertIn('ElvatonSaga/ElvatonSaga/ExternalFonts/' + package_inspect.FONT_LICENSE, names)

    def test_add_files_replaces_and_removes_old_ones(self):
        write(os.path.join(self.pkg, package_inspect.DOC_HOWTO), '古い説明')
        os.remove(os.path.join(self.fonts, package_inspect.FONT_LICENSE))
        evsgame = os.path.join(self.pkg, FONT_REL, 'EvsGame-Regular.ttf')
        code, text = self.add_files('--allow-evsgame-font')
        self.assertEqual(code, 0, text)
        self.assertTrue(os.path.isfile(evsgame))
        with open(os.path.join(self.pkg, package_inspect.DOC_HOWTO), encoding='utf-8') as f:
            self.assertEqual(f.read(), '始め方')
        self.assertFalse(os.path.exists(os.path.join(self.pkg, FONT_REL, package_inspect.FONT_LICENSE)), '元に無い物は残さない')
        # 許さない書き出しへ戻すと、前に入れた EvsGame は外れる。2 回目も同じ
        for _ in range(2):
            code, text = self.add_files()
            self.assertEqual(code, 0, text)
            self.assertFalse(os.path.exists(evsgame))

    def test_add_files_needs_package(self):
        self.assertEqual(run('add-files', os.path.join(SCRATCH, 'nothing'), '--project-root', self.project)[0], 1)

    # --- 本物の文書 ---
    def test_real_documents_are_ready(self):
        version = package_inspect.read_project_version(PROJECT)
        self.assertTrue(version)
        for name in package_inspect.PACKAGE_DOCS:
            text = package_inspect.read_package_text(os.path.join(PROJECT, package_inspect.DOC_SOURCE_DIR, name))
            self.assertTrue(text and text.strip(), name)
        history = package_inspect.read_package_text(os.path.join(PROJECT, package_inspect.DOC_SOURCE_DIR, package_inspect.DOC_HISTORY))
        self.assertIn(version, package_inspect.HISTORY_HEADING_RE.findall(history))

    # --- 大きさの上限（20.05.02）---
    def test_unpacked_size_limit(self):
        out = os.path.join(self.out, 'm.json')
        self.inspect(out=out)
        with open(out, encoding='utf-8') as f:
            total = json.load(f)['identity']['total_bytes']
        code, text = self.inspect('--max-bytes', str(total))
        self.assertEqual(code, 0, text)
        self.assertNotIn('上限', text)
        code, text = self.inspect('--max-bytes', str(total - 1))
        self.assertEqual(code, 0, text)
        self.assertIn('警告：展開した後の大きさが上限を超えています', text)

    # --- zip の見分けの記録（21.02.03）---
    def test_zip_record_matches_zip_and_stays_outside(self):
        out = os.path.join(self.out, 'a.zip')
        record = os.path.join(self.pkg, 'record.json')  # わざと配布物の中に置いても、zip には入らない
        for _ in range(2):
            code, text = run('zip', os.path.dirname(self.pkg), '--out', out, '--record', record, '--project-root', self.project)
            self.assertEqual(code, 0, text)
            with open(out, 'rb') as f:
                digest = hashlib.sha256(f.read()).hexdigest()
            with open(record, encoding='utf-8') as f:
                data = json.load(f)
            self.assertEqual(data['sha256'], digest)
            self.assertIn(digest, text)
            self.assertEqual(data['zip'], 'a.zip')
            self.assertEqual(data['zip_bytes'], os.path.getsize(out))
            self.assertEqual((data['config'], data['project_version']), ('Development', '0.2.0'))
            self.assertIn('commit', data)
            with zipfile.ZipFile(out) as z:
                self.assertEqual(len(z.namelist()), data['file_count'])
                self.assertEqual(sum(i.file_size for i in z.infolist()), data['unpacked_bytes'])
                self.assertNotIn('ElvatonSaga/record.json', z.namelist())

    def test_failed_zip_keeps_old_zip_and_record(self):
        out, record = os.path.join(self.out, 'a.zip'), os.path.join(self.out, 'a_record.json')
        argv = ['zip', os.path.dirname(self.pkg), '--out', out, '--record', record, '--project-root', self.project]
        self.assertEqual(run(*argv)[0], 0)
        with open(record, 'rb') as f:
            before = f.read()
        os.remove(os.path.join(self.pkg, 'ElvatonSaga.exe'))
        self.assertEqual(run(*argv)[0], 1)
        self.assertTrue(os.path.exists(out))
        with open(record, 'rb') as f:
            self.assertEqual(f.read(), before)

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
        self.assertIn('比べた結果：同じ', text)
        self.assertRegex(text, r'  合計：([\d,]+) / \1 / \+0')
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
        # フォルダごとの大きさ（20.05.03）：前・後・差。無くなったフォルダと増えたフォルダも出る
        self.assertIn('  （いちばん上）：', text)
        self.assertIn('  Engine/Content/Slate：1 / 0 / -1', text)
        self.assertIn('  Engine/Content：0 / 1 / +1', text)
        self.assertRegex(text, r'  合計：[\d,]+ / [\d,]+ / \+6')
        self.assertIn('比べた結果：違いが 3 件', text)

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
