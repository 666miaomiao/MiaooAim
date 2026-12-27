"""Exercise USB assembly with synthetic ESP-IDF outputs, without a board or SDK."""
from functools import reduce
import hashlib
import json
from operator import xor
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
import package_usb as usb
sys.path.pop(0)

VERSION = '2.4.5'
NUMBER = 202040501


def esp_image(payload):
    image = bytearray(24)
    image[0], image[1], image[12], image[23] = 0xe9, 1, 9, 1
    image += struct.pack('<II', 0x3c000020, len(payload)) + payload
    image += bytes(15 - len(image) % 16)
    image.append(reduce(xor, payload, 0xef))
    return image + hashlib.sha256(image).digest()


def application(version=VERSION, number=NUMBER, extra=b''):
    descriptor = bytearray(256)
    descriptor[:4] = bytes.fromhex('3254cdab')
    descriptor[16:16+len(version)] = version.encode()
    descriptor[48:64] = b'epaper_uploader\0'
    policy = b'"ota_supported":false,"ota_policy":"usb-community"'
    return esp_image(descriptor + struct.pack('<I', number) + policy + extra)


def table_entries(layout):
    body = b''.join(struct.pack('<2sBBLL16sL', b'\xaa\x50', *fields, label.encode(), 0)
                    for label, fields in layout.items())
    return body + b'\xeb\xeb' + b'\xff' * 14 + hashlib.md5(body).digest()


class UsbPackage(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.build = self.root / 'build'
        self.out = self.root / 'output/usb'
        self.sdk = self.root / 'sdk'
        self.write('version.json', {'version': VERSION, 'stable': '2.4.4', 'changes': ['Test']})
        self.write('src/config/edition.txt', b'all\n')
        self.project = dict(project_name='epaper_uploader', target='esp32s3', project_version=VERSION,
                            app_bin='epaper_uploader.bin', config_file=str(self.root / 'sdkconfig'),
                            project_path=str(self.root), build_dir=str(self.build), idf_path=str(self.sdk))
        self.plan = dict(flash_files={hex(offset): name for offset, (name, _) in usb.PLAN.items()},
                         flash_settings=dict(flash_size='16MB', flash_mode='dio', flash_freq='80m'),
                         extra_esptool_args=dict(chip='esp32s3'))
        self.command = {'file': str(self.root / 'src/main/http_app.c'),
                        'command': f'cc -DMSP_BUILD_NUMBER={NUMBER} -c src/main/http_app.c'}
        self.write('build/project_description.json', self.project)
        self.write('build/flasher_args.json', self.plan)
        self.write('build/compile_commands.json', [self.command])
        self.write('build/bootloader/bootloader.bin', esp_image(bytes(32)))
        self.write('build/partition_table/partition-table.bin', table_entries(usb.LAYOUT))
        self.write('build/epaper_uploader.bin', application())
        self.write('build/ota_data_initial.bin', b'\xff' * 8192)
        self.fonts = b'fonts' + b'\xff' * (0x2e0000 - 5)
        self.write('build/fontfs.bin', self.fonts)
        for name in usb.FONT_FILES:
            self.write('src/spiffs_image/' + name, b'test font')
        self.write('build/config/sdkconfig.h', b'#define CONFIG_SPIFFS_PAGE_SIZE 256\r\n'
                   b'#define CONFIG_SPIFFS_OBJ_NAME_LEN 32\r\n#define CONFIG_SPIFFS_META_LENGTH 4\r\n'
                   b'#define CONFIG_SPIFFS_USE_MAGIC 1\r\n#define CONFIG_SPIFFS_USE_MAGIC_LENGTH 1\r\n')
        env = patch.dict(os.environ, {'IDF_PATH': str(self.sdk)})
        env.start()
        self.addCleanup(env.stop)
        gen = patch.object(usb.subprocess, 'run', side_effect=self.spiffsgen)
        gen.start()
        self.addCleanup(gen.stop)

    def write(self, name, data):
        file = self.root / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(data if isinstance(data, (bytes, bytearray)) else json.dumps(data).encode())

    def spiffsgen(self, args, **kwargs):
        self.assertEqual(Path(args[1]), self.sdk / 'components/spiffs/spiffsgen.py')
        self.assertEqual(args[5:], ['--page-size=256', '--obj-name-len=32', '--meta-len=4',
                                    '--use-magic', '--use-magic-len'])
        Path(args[4]).write_bytes(self.fonts)

    def reject(self, reason, tag=None):
        with self.assertRaisesRegex(ValueError, reason):
            usb.package(self.root, self.build, self.out, tag)
        self.assertFalse(self.out.exists())

    def test_image_is_fresh_and_checksum_matches(self):
        result = usb.package(self.root, self.build, self.out, 'v2.4.5')
        name = 'MiaooAim-All-v2.4.5-full-16MiB.bin'
        self.assertEqual(result['build'], NUMBER)
        self.assertEqual({f.name for f in self.out.iterdir()}, {name, 'SHA256SUMS'})
        image = (self.out / name).read_bytes()
        self.assertEqual(len(image), 16777216)
        self.assertEqual((self.out / 'SHA256SUMS').read_bytes(),
                         (hashlib.sha256(image).hexdigest() + '  ' + name + '\n').encode())
        for pos, (file, _) in usb.PLAN.items():
            raw = (self.build / file).read_bytes()
            self.assertEqual(image[pos:pos+len(raw)], raw)
        for lo, hi in ((0x9000, 0x20000), (0x4a0000, 0x940000), (0xc20000, 0x1000000)):
            self.assertEqual(image.count(255, lo, hi), hi - lo)
        with self.assertRaisesRegex(ValueError, 'new output'):
            usb.package(self.root, self.build, self.out)
        self.assertEqual((self.out / name).read_bytes(), image)

    def test_tag_and_edition(self):
        self.reject('Tag', 'v2.4.4')
        self.reject('Tag', 'v2.4.4-rc.1')
        self.reject('Tag', 'v2.4.5-rc.0')
        self.reject('Tag', 'v2.4.5-latest')
        self.write('src/config/edition.txt', b'msp42')
        self.reject('community firmware')

    def test_test_tags_keep_numeric_identity(self):
        for suffix in ('alpha.1', 'beta.2', 'rc.10'):
            out = self.out / suffix
            result = usb.package(self.root, self.build, out, 'v2.4.5-' + suffix)
            self.assertEqual(result['build'], NUMBER)
            self.assertEqual(result['file'], 'MiaooAim-All-v2.4.5-full-16MiB.bin')

    def test_wrong_target_version_or_override(self):
        for field, value in [('target', 'esp32'), ('project_version', '2.4.4'), ('project_path', '/wrong'),
                             ('build_dir', '/other'), ('config_file', '/other/sdkconfig')]:
            with self.subTest(field=field):
                self.write('build/project_description.json', {**self.project, field: value})
                self.reject('Project path')

    def test_compile_flags(self):
        for cmd in ('cc', 'cc -DMSP_BUILD_NUMBER=202040500',
                    self.command['command'] + ' -DMSP_EDITION_42=1',
                    self.command['command'] + ' -DMSP_BUILD_NUMBER=102040500'):
            self.write('build/compile_commands.json', [{**self.command, 'command': cmd}])
            self.reject('compiled HTTP module')

    def test_no_extra_or_redirected_flash_segments(self):
        for pos, name in [('0x9000', 'nvs.bin'), ('0x20000', '../different.bin'), ('0xc20000', 'gallery.bin')]:
            self.write('build/flasher_args.json',
                       {**self.plan, 'flash_files': {**self.plan['flash_files'], pos: name}})
            self.reject('flash plan')
        self.write('build/flasher_args.json', b'{"flash_files": {}, "flash_files": {}}')
        self.reject('Duplicate key')

    def test_wrong_layout_or_nonempty_ota_selection(self):
        self.write('build/ota_data_initial.bin', bytes(8192))
        self.reject('OTA data')
        self.write('build/partition_table/partition-table.bin',
                   table_entries({**usb.LAYOUT, 'ota_1': (0, 18, 0x4a0000, 0x480000)}))
        self.reject('partition layout')

    def test_image_integrity_and_build_policy(self):
        for app, reason in [(application(version='2.4.4'), 'application version'),
                            (application(number=102040500), 'build number'),
                            (application(extra=b'MSP_OTA_BUILD=102040500'), 'USB policy'),
                            (application(extra=b'/ota/install'), 'USB policy'),
                            (application()[:-1], 'checksum'), (application() + b'xx', 'checksum')]:
            self.write('build/epaper_uploader.bin', app)
            self.reject(reason)
        self.write('build/bootloader/bootloader.bin', bytes(64))
        self.reject('ESP32-S3 header')

    def test_fontfs_requires_validated_inputs(self):
        self.write('build/fontfs.bin', b'wrong' + self.fonts[5:])
        self.reject('fontfs differs')
        self.write('src/spiffs_image/photo.jpg', b'not a build input')
        self.reject('Unexpected or missing fontfs files')


if __name__ == '__main__':
    unittest.main()
