"""Exercise the shortcuts without invoking ESP-IDF, fetching packages or opening a port."""
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

SRC = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SRC / 'tools'))
import windows_build as helper
sys.path.pop(0)


class WindowsBuildTest(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        for name in ('CMakeLists.txt', 'partitions.csv', 'src/tools/requirements-fonts.txt',
                     'src/main/app_main.c', 'src/config/edition.txt', 'version.json'):
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('all\n', encoding='utf8')
        (self.root / 'version.json').write_text(json.dumps(
            dict(version='2.4.5', stable='2.4.4', changes=['Example'])), encoding='utf8')

    def test_reject_bad_root_and_target(self):
        for root, target in [(self.root / 'bad folder', ''), (self.root, 'esp32')]:
            with self.assertRaises(ValueError):
                helper.check_project(root, target)
        for entry in ('CONFIG_IDF_TARGET="esp32"', 'CONFIG_ESPTOOLPY_FLASHSIZE="8MB"'):
            (self.root / 'sdkconfig').write_text(entry, encoding='utf8')
            with self.assertRaisesRegex(ValueError, 'sdkconfig'):
                helper.check_project(self.root, '')

    def test_check_only_does_not_install_or_build(self):
        with patch.object(helper, 'ROOT', self.root), patch.object(helper, 'check_idf'), \
                patch.object(sys, 'argv', ['launcher', 'check']), patch.dict(os.environ, IDF_TARGET='esp32s3'), \
                patch.object(helper.subprocess, 'run') as probe, patch.object(helper, 'package') as package:
            probe.return_value.returncode = 1
            helper.main()
            self.assertEqual(probe.call_count, 1)
            self.assertIn('-c', probe.call_args.args[0])
            package.assert_not_called()
            self.assertFalse((self.root / 'output').exists())

    def test_install_uses_project_cache_and_never_mutates_parent_path(self):
        def install(*args, **kwargs):
            self.assertIn('--target', args)
            target = Path(args[args.index('--target')+1])
            self.assertTrue(target.is_relative_to(self.root / 'output'))
            target.mkdir()

        env_path = os.getenv('PYTHONPATH')
        with patch.object(helper, 'run', side_effect=install) as pip, \
                patch.object(helper.subprocess, 'run') as probe:
            probe.side_effect = [subprocess.CompletedProcess([], rc) for rc in (1, 0, 0)]
            env = helper.fonts_env(self.root, True)
            self.assertTrue(Path(env['PYTHONPATH']).is_dir())
            self.assertEqual(helper.fonts_env(self.root, True)['PYTHONPATH'], env['PYTHONPATH'])
            self.assertEqual(os.getenv('PYTHONPATH'), env_path)
            pip.assert_called_once()

    def test_failed_build_never_packages_an_old_bin(self):
        with patch.object(helper, 'ROOT', self.root), patch.object(helper, 'check_idf', return_value='idf.py'), \
                patch.object(helper, 'fonts_env', return_value={}), patch.object(helper, 'package') as package, \
                patch.object(sys, 'argv', ['launcher', 'package']), patch.dict(os.environ, IDF_TARGET='esp32s3'), \
                patch.object(helper, 'run', side_effect=subprocess.CalledProcessError(1, ['idf.py'])) as runner:
            with self.assertRaises(subprocess.CalledProcessError):
                helper.main()
            runner.assert_called_once_with(sys.executable, 'idf.py', 'build', env={})
            package.assert_not_called()

    def test_package_requires_successful_matching_build(self):
        build = self.root / 'build'
        build.mkdir()
        (build / 'epaper_uploader.bin').write_bytes(b'test')
        metadata = dict(project_version='2.4.4', target='esp32s3', project_path=str(self.root))
        description = build / 'project_description.json'
        with patch.object(helper, 'ROOT', self.root), patch.object(helper, 'check_idf', return_value='idf.py'), \
                patch.object(helper, 'fonts_env', return_value={}), patch.object(helper, 'run') as runner, \
                patch.object(sys, 'argv', ['launcher', 'package']), patch.dict(os.environ, IDF_TARGET='esp32s3'), \
                patch.object(helper, 'package', return_value=dict(file='test.bin', sha256='test')) as package:
            description.write_text(json.dumps(metadata), encoding='utf8')
            with self.assertRaises(ValueError):
                helper.main()
            package.assert_not_called()
            metadata['project_version'] = '2.4.5'
            description.write_text(json.dumps(metadata), encoding='utf8')
            helper.main()
            self.assertEqual(runner.call_count, 2)
            package.assert_called_once()
            self.assertEqual(package.call_args.args[2].parent, self.root / 'output/usb')


if __name__ == '__main__':
    unittest.main()
