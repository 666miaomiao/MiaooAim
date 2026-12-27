"""Offline version and two-checkout tests. All CLI writes target disposable copies."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import version_manager as vm
sys.path.pop(0)


def manifest(**overrides):
    return {'version': '2.4.5', 'stable': '2.4.4', 'changes': ['改进本地保存。'], **overrides}


class VersionIdentity(unittest.TestCase):
    def test_numeric_order_and_carry(self):
        for version, number in [('1.0.0', 101000000), ('2.4.9', 102040900),
                                ('2.4.10', 102041000), ('2.4.99', 102049900),
                                ('2.5.0', 102050000), ('2.99.99', 102999900),
                                ('3.0.0', 103000000), ('99.99.99', 199999900)]:
            with self.subTest(version=version):
                self.assertEqual(vm.build_number(version, 'official'), number)
                self.assertEqual(vm.build_number(version, 'community'), number + 100000001)
        self.assertLess(vm.parse_version('2.4.9'), vm.parse_version('2.4.10'))
        with self.assertRaises(ValueError):
            vm.build_number('2.4.5', 'other')

    def test_only_canonical_device_versions(self):
        for value in (None, True, 245, '', '0.1.0', '02.4.5', '2.04.5', '2.4.05',
                      '100.0.0', '2.100.5', '2.4.100', '2.4.-1', '2.4', 'v2.4.5',
                      '2.4.5-rc.1', '2.4.5+meta', '2.4.5\n', ' 2.4.5', '2.４.5'):
            with self.subTest(value=value), self.assertRaises(ValueError):
                vm.parse_version(value)

    def test_manifest_shape_and_stable_boundary(self):
        good = manifest(version='2.4.10', stable='2.4.9')
        self.assertEqual(vm.parse_manifest(vm.canonical(good)), good)
        self.assertFalse(vm.summary(good)['published'])
        self.assertTrue(vm.summary(manifest(stable='2.4.5'))['published'])
        duplicate = '{"version":"2.4.1","version":"2.4.5","stable":"2.4.4","changes":["ok"]}'
        invalid = [None, [], {}, manifest(extra=True), manifest(stable='2.4.10'),
                   manifest(version='2.4'), manifest(stable='2.4.04')]
        invalid += [manifest(changes=x) for x in ('text', [], [1], [''], [' blank'], ['a\nb'],
                                                 ['a\0b'], ['<!-- miaooaim:version -->'])]
        for raw in [duplicate, '{broken', *(json.dumps(x) for x in invalid)]:
            with self.subTest(raw=raw), self.assertRaises(ValueError):
                vm.parse_manifest(raw)

    def test_tag_is_bound_to_version_without_changing_build(self):
        data = manifest()
        self.assertEqual(vm.release_tag(data), 'v2.4.5')
        for tag in ('v2.4.5', 'v2.4.5-alpha.1', 'v2.4.5-beta.12', 'v2.4.5-rc.2'):
            with self.subTest(tag=tag):
                notes = vm.release_notes(data, tag)
                for item in (tag, '102040500', '202040501', data['changes'][0]):
                    self.assertIn(item, notes)
        for tag in ('2.4.5', 'v2.4.4', 'v2.4.50', 'v2.4.5-alpha', 'v2.4.5-beta.0',
                    'v2.4.5-rc.01', 'v2.4.5-nightly.1', 'v2.4.5/next'):
            with self.subTest(tag=tag), self.assertRaises(ValueError):
                vm.release_tag(data, tag)


class VersionCheckouts(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name).resolve()
        self.official = self.base / 'official'
        self.public = self.base / 'community'
        self.local_tool = self.official / 'tools/version_manager.py'
        self.public_tool = self.public / 'src/tools/version_manager.py'
        for script in (self.local_tool, self.public_tool):
            script.parent.mkdir(parents=True)
            shutil.copyfile(ROOT / 'tools/version_manager.py', script)
        self.edition = self.public / 'src/config/edition.txt'
        self.edition.parent.mkdir()
        self.edition.write_bytes(b'all\n')
        for root, docs in [(self.official, ['README.md', 'CHANGELOG.md']),
                           (self.public, ['README.md', 'README.zh-CN.md', 'docs/CHANGELOG.md'])]:
            (root / 'version.json').write_bytes(vm.canonical(manifest()))
            for doc in docs:
                path = root / doc
                path.parent.mkdir(exist_ok=True)
                path.write_bytes(f'prefix\r\n{vm.START}\r\nold\r\n{vm.END}\r\nsuffix\r\n'.encode())
        self.peer = ['--community', str(self.public)]

    def cli(self, *args, public=False, ok=True):
        script = self.public_tool if public else self.local_tool
        result = subprocess.run([sys.executable, '-B', '-X', 'utf8', str(script), *args],
                                cwd=self.base, capture_output=True, encoding='utf8', timeout=20)
        self.assertEqual(result.returncode == 0, ok, result.stdout + result.stderr)
        self.assertNotIn('Traceback', result.stderr)
        return result.stdout if ok else result.stderr

    def snapshot(self):
        return {p: p.read_bytes() for p in self.base.rglob('*') if p.is_file()}

    def test_check_does_not_write_sync_is_idempotent(self):
        before = self.snapshot()
        self.assertIn('README.md', self.cli('check', *self.peer, ok=False))
        self.assertEqual(self.snapshot(), before)
        self.cli('sync', *self.peer)
        self.cli('check', *self.peer, '--tag', 'v2.4.5-rc.1')
        self.cli('check', public=True)
        self.cli('check', '--tag', 'v2.4.4', public=True, ok=False)
        for p, raw in self.snapshot().items():
            if p.suffix == '.md':
                self.assertTrue(raw.startswith(b'prefix\r\n'))
                self.assertTrue(raw.endswith(b'\r\nsuffix\r\n'))
                self.assertNotIn(b'\n', raw.replace(b'\r\n', b''))
        self.assertEqual(vm.synchronize(self.official, manifest(), self.public), {})
        drift = self.public / 'README.zh-CN.md'
        drift.write_bytes(drift.read_bytes().replace(b'202040501', b'202040401'))
        self.assertIn(drift.name, self.cli('check', *self.peer, ok=False))
        self.cli('sync', public=True)
        self.assertIn(b'202040501', drift.read_bytes())

    def test_set_updates_both_checkouts_but_keeps_formal_version(self):
        self.cli('set', '2.4.10', '--change', '第一条', '--change', 'Second', *self.peer)
        expected = manifest(version='2.4.10', changes=['第一条', 'Second'])
        for root in (self.official, self.public):
            self.assertEqual(vm.read_manifest(root), expected)
            self.assertIn('2.4.4', (root / 'README.md').read_text(encoding='utf8'))
        data = json.loads(self.cli('show', public=True))
        self.assertEqual((data['official'], data['community']), (102041000, 202041001))
        self.assertFalse(data['published'])
        self.assertIn('第一条', self.cli('notes', '--tag', 'v2.4.10-rc.1'))
        self.assertIn('Second', (self.public / 'docs/CHANGELOG.md').read_text(encoding='utf8'))
        self.cli('check', *self.peer)
        before = self.snapshot()
        for version in ('2.4.10', '2.4.9'):
            self.cli('set', version, '--change', 'rejected', *self.peer, ok=False)
        self.assertEqual(self.snapshot(), before)

    def test_next_cycle_preserves_an_approved_release_once(self):
        for root in (self.official, self.public):
            (root / 'version.json').write_bytes(vm.canonical(manifest(stable='2.4.5')))
        self.cli('sync', *self.peer)
        self.cli('set', '2.5.0', '--change', 'Next change', *self.peer)
        self.cli('sync', *self.peer)
        for log in (self.official / 'CHANGELOG.md', self.public / 'docs/CHANGELOG.md'):
            content = log.read_text(encoding='utf8')
            self.assertEqual(content.count('## v2.4.5 正式版'), 1)
            self.assertEqual(content.count('改进本地保存。'), 1)
            self.assertLess(content.index('Next change'), content.index('## v2.4.5 正式版'))

    def test_incompatible_peer_or_bad_section_never_writes_either_tree(self):
        for peer in (manifest(version='2.4.9'), manifest(stable='2.4.3')):
            (self.public / 'version.json').write_bytes(vm.canonical(peer))
            before = self.snapshot()
            self.cli('sync', *self.peer, ok=False)
            self.assertEqual(self.snapshot(), before)
        (self.public / 'version.json').write_bytes(vm.canonical(manifest()))
        self.edition.write_bytes(b'msp42\n')
        self.cli('sync', *self.peer, ok=False)
        self.edition.write_bytes(b'all\n')
        for text in ('missing', vm.END + vm.START, vm.START + vm.END + vm.START):
            (self.public / 'docs/CHANGELOG.md').write_bytes(text.encode())
            before = self.snapshot()
            self.cli('set', '2.4.6', '--change', 'rejected', *self.peer, ok=False)
            self.assertEqual(self.snapshot(), before)


if __name__ == '__main__':
    unittest.main()
