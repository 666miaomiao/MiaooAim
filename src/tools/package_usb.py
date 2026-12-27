#!/usr/bin/env python3
"""Verify and assemble an offline ESP32-S3 community USB image. Never flash or sign."""
import argparse
from functools import reduce
import hashlib
import json
from operator import xor
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

if __package__:
    from .partition_parse import parse_partition_table
    from .version_manager import build_number, read_manifest, release_tag
else:
    from partition_parse import parse_partition_table
    from version_manager import build_number, read_manifest, release_tag

ROOT = Path(__file__).resolve().parents[2]
FLASH_BYTES = 0x1000000
# Type, subtype, offset, length. Only factory build outputs may populate flash.
LAYOUT = {
    'nvs': (1, 2, 0x9000, 0xc000), 'otadata': (1, 0, 0x15000, 0x2000),
    'phy_init': (1, 1, 0x17000, 0x1000), 'ota_0': (0, 16, 0x20000, 0x480000),
    'ota_1': (0, 17, 0x4a0000, 0x480000), 'coredump': (1, 3, 0x920000, 0x20000),
    'fontfs': (1, 130, 0x940000, 0x2e0000), 'spiffs': (1, 130, 0xc20000, 0x3e0000),
}
PLAN = {
    0: ('bootloader/bootloader.bin', 0x8000),
    0x8000: ('partition_table/partition-table.bin', 0x1000),
    0x15000: ('ota_data_initial.bin', 0x2000),
    0x20000: ('epaper_uploader.bin', 0x480000),
    0x940000: ('fontfs.bin', 0x2e0000),
}
FONT_FILES = {'almanac.bin'} | {'fonts/' + n for n in (
    'alm-OFL.txt', 'alm16.mef', 'alm24.mef', 'alm32.mef', 'alm48.mef',
    'almanac-manifest.json', 'almanac-metrics.json', 'almanac-preview.ttf',
    'almanac16.mef', 'almanac48.mef', 'almanac84.mef', 'cjk24.mef', 'cjk32.mef',
)}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read_file(base, name, limit):
    f = base / name
    require(f.resolve() == f and f.is_file() and 0 < f.stat().st_size <= limit,
            f'Missing, redirected or oversized file: {name}')
    return f.read_bytes()


def read_metadata(build, name, limit):
    def unique(pairs):
        obj = dict(pairs)
        require(len(obj) == len(pairs), f'Duplicate key in {name}')
        return obj
    return json.loads(read_file(build, name, limit), object_pairs_hook=unique)


def check_image(data, version=None, number=None):
    """Check ESP-IDF segment boundaries, XOR checksum and appended image SHA-256."""
    require(len(data) >= 24 and data[0] == 0xe9 and 1 <= data[1] <= 16
            and data[12:14] == b'\x09\x00' and data[23] == 1, 'Invalid ESP32-S3 header')
    pos, checksum = 24, 0xef
    for index in range(data[1]):
        size = int.from_bytes(data[pos+4:pos+8], 'little')
        pos += 8
        require(pos + size <= len(data) and (index or not version or size >= 256),
                'Bad image segment length')
        checksum = reduce(xor, memoryview(data)[pos:pos+size], checksum)
        pos += size
    end = (pos | 15) + 1
    require(end + 32 == len(data) and data[end-1] == checksum
            and hashlib.sha256(data[:end]).digest() == data[end:], 'Invalid image checksum or digest')
    if version is None:
        return
    require(data[32:36] == bytes.fromhex('3254cdab') and data[80:96] == b'epaper_uploader\0'
            and data[48:80].split(b'\0', 1)[0] == version.encode('ascii'), 'Wrong application version')
    require(data.count(number.to_bytes(4, 'little')) == 1
            and b'"ota_supported":false,"ota_policy":"usb-community"' in data
            and all(marker not in data for marker in (b'MSP_OTA_BUILD=', b'/ota/check', b'/ota/install')),
            'Wrong build number or USB policy')


def check_fonts(root, build, data, idf):
    """Regenerate fontfs from the exact allowlist and SDK settings used by IDF."""
    source = root / 'src/spiffs_image'
    files = {f.relative_to(source).as_posix() for f in source.rglob('*') if not f.is_dir()}
    require(files == FONT_FILES and all((source / f).resolve() == source / f for f in files),
            'Unexpected or missing fontfs files')
    require(len(data) == LAYOUT['fontfs'][3] and data.count(255) < len(data), 'Invalid fontfs size or content')
    require(os.getenv('IDF_PATH') and Path(os.environ['IDF_PATH']).resolve() == Path(idf).resolve(),
            'Activate the ESP-IDF environment used to build this project')
    cfg = read_file(build, 'config/sdkconfig.h', 1024 * 1024).decode()
    flags = dict(re.findall(r'^#define CONFIG_SPIFFS_(\w+) +(\d+)\r?$', cfg, re.M))
    args = [f'--{k.lower().replace("_", "-")}={flags[k]}' for k in ('PAGE_SIZE', 'OBJ_NAME_LEN')]
    args.append('--meta-len=' + flags['META_LENGTH'])
    if flags.get('USE_MAGIC') == '1':
        args.append('--use-magic')
    if flags.get('USE_MAGIC_LENGTH') == '1':
        args.append('--use-magic-len')
    with TemporaryDirectory() as tmp:
        target = Path(tmp) / 'fontfs.bin'
        generator = Path(os.environ['IDF_PATH']) / 'components/spiffs/spiffsgen.py'
        subprocess.run([sys.executable, str(generator), hex(len(data)), str(source), str(target), *args],
                       check=True, timeout=90)
        require(target.read_bytes() == data, 'fontfs differs from the verified resource set')


def assemble(root, build, version, number):
    project = read_metadata(build, 'project_description.json', 4 << 20)
    require(project['project_name'] == 'epaper_uploader' and project['target'] == 'esp32s3'
            and project['project_version'] == version and project['app_bin'] == PLAN[0x20000][0]
            and Path(project['config_file']).resolve() == root / 'sdkconfig'
            and Path(project['project_path']).resolve() == root and Path(project['build_dir']).resolve() == build,
            'Project path, target or version mismatch')
    recipe = read_metadata(build, 'flasher_args.json', 65536)
    require(recipe['flash_files'] == {hex(pos): name for pos, (name, _) in PLAN.items()}
            and recipe['flash_settings'] == {'flash_size': '16MB', 'flash_mode': 'dio', 'flash_freq': '80m'}
            and recipe['extra_esptool_args']['chip'] == 'esp32s3', 'Unexpected flash plan')
    commands = read_metadata(build, 'compile_commands.json', 64 << 20)
    flags = [c['command'] for c in commands if Path(c['file']).resolve() == root / 'src/main/http_app.c']
    require(len(flags) == 1 and re.findall(r'-DMSP_BUILD_NUMBER=(\S+)', flags[0]) == [str(number)]
            and '-DMSP_OTA_BUILD' not in flags[0] and '-DMSP_EDITION_42' not in flags[0],
            'Expected the community build number in the compiled HTTP module')
    # All user partitions, the recovery slot and all gaps start and stay erased.
    image = bytearray(b'\xff') * FLASH_BYTES
    for pos, (name, limit) in PLAN.items():
        payload = read_file(build, name, limit)
        if pos == 0:
            check_image(payload)
        elif pos == 0x8000:
            entries = parse_partition_table(payload, require_md5=True)
            actual = {p.label: (p.type, p.subtype, p.offset, p.size) for p in entries}
            require(actual == LAYOUT, 'Unexpected dual-slot partition layout')
        elif pos == 0x15000:
            require(payload == b'\xff' * limit, 'OTA data must be erased')
        elif pos == 0x20000:
            check_image(payload, version, number)
        elif pos == 0x940000:
            check_fonts(root, build, payload, project['idf_path'])
        image[pos:pos+len(payload)] = payload
    return image


def package(root, build, out, tag=None):
    root, build = root.resolve(), build.resolve()
    require(not out.exists() and not out.is_symlink(), 'Choose a new output directory')
    manifest = read_manifest(root)
    release_tag(manifest, tag)
    # Prerelease labels are for testing. The device ABI and filenames stay numeric.
    version = manifest['version']
    require(read_file(root, 'src/config/edition.txt', 256).strip() == b'all', 'Only community firmware is allowed')
    number = build_number(version, 'community')
    image = assemble(root, build, version, number)
    name = f'MiaooAim-All-v{version}-full-16MiB.bin'
    digest = hashlib.sha256(image).hexdigest()
    out.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=out.parent) as tmp:
        tmp = Path(tmp)
        (tmp / name).write_bytes(image)
        (tmp / 'SHA256SUMS').write_text(f'{digest}  {name}\n', encoding='ascii', newline='\n')
        tmp.rename(out)
    return {'version': version, 'build': number, 'file': name, 'sha256': digest}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT / 'build')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--tag', help='Check vX.Y.Z or a matching -alpha.N/-beta.N/-rc.N test tag. '
                        'The suffix changes neither the OTA build number nor the image filename.')
    args = parser.parse_args()
    try:
        result = package(ROOT, args.build, args.out, args.tag)
    except (ValueError, KeyError, TypeError, OSError, subprocess.SubprocessError) as exc:
        parser.error(str(exc))
    print(json.dumps(result))


if __name__ == '__main__':
    main()
