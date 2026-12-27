#!/usr/bin/env python3
"""Pinned OFL Noto source -> almanac-only static 700 subset; valid cache is immutable."""
import argparse
import hashlib
import json
from pathlib import Path
import urllib.request

COMMIT = 'bd8f81ddb5c74d5c8897b36ad88b440266245103'
BASE = f'https://raw.githubusercontent.com/google/fonts/{COMMIT}/ofl/notosanssc/'
SOURCE_URL = BASE + 'NotoSansSC%5Bwght%5D.ttf'
SOURCE_SHA256 = 'a3041811a78c361b1de50f953c805e0244951c21c5bd412f7232ef0d899af0da'
LICENSE_URL = BASE + 'OFL.txt'
LICENSE_SHA256 = '1c05c68c34f9708415aada51f17e1b0092d2cea709bf4a94cd38114f9e73d7d9'
WEEKDAY_CHARS = '星期一二三四五六日天'


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def charset(root):
    from gen_ext_font import load_extra_chars
    chars = set(load_extra_chars(root / 'tools/almanac/characters.txt'))
    chars.update(load_extra_chars(root / 'tools/almanac/native-characters.txt'))
    chars.update('另项0123456789MiaooAim年月日农历闰星期民俗参考老黄历时节·宜忌')
    chars.update(WEEKDAY_CHARS)
    chars.update(chr(cp) for cp in range(32, 127))
    return ''.join(sorted(chars, key=ord))


def _download(path, url, expected):
    if path.exists():
        if sha(path) != expected:
            raise ValueError('Pinned font/license hash mismatch: ' + str(path))
        return
    temporary = path.with_suffix(path.suffix + '.download')
    try:
        with urllib.request.urlopen(url, timeout=90) as response, temporary.open('wb') as output:
            while True:
                block = response.read(1024 * 1024)
                if not block:
                    break
                output.write(block)
        if sha(temporary) != expected:
            raise ValueError('Downloaded font/license differs from pinned SHA256')
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def prepare(root, out_dir):
    from fontTools import subset
    from fontTools.ttLib import TTFont
    from fontTools.varLib.instancer import instantiateVariableFont
    root, out = Path(root).resolve(), Path(out_dir).resolve()
    out.mkdir(parents=True, exist_ok=True)
    variable, license_file = out / 'NotoSansSC-VF.ttf', out / 'OFL.txt'
    static, manifest_path = out / 'AlmanacSans700.ttf', out / 'font-source.json'
    _download(variable, SOURCE_URL, SOURCE_SHA256)
    _download(license_file, LICENSE_URL, LICENSE_SHA256)
    characters = charset(root)
    chars_hash = hashlib.sha256(characters.encode('utf-8')).hexdigest()
    if static.is_file() and manifest_path.is_file():
        cached = json.loads(manifest_path.read_text(encoding='utf-8'))
        if (cached.get('commit') == COMMIT and cached.get('source_sha256') == SOURCE_SHA256
                and cached.get('license_sha256') == LICENSE_SHA256 and cached.get('weight') == 700
                and cached.get('charset_sha256') == chars_hash and cached.get('static_sha256') == sha(static)):
            return static, cached
    font = TTFont(variable, recalcTimestamp=False)
    cmap = font.getBestCmap()
    missing = [ch for ch in characters if ord(ch) not in cmap]
    if missing:
        raise ValueError('Noto source lacks required characters: ' + repr(missing))
    options = subset.Options()
    options.recalc_timestamp = False
    options.name_IDs = [0, 1, 2, 3, 4, 5, 6, 13, 14, 16, 17]
    sub = subset.Subsetter(options=options)
    sub.populate(unicodes=[ord(ch) for ch in characters])
    sub.subset(font)
    if 'fvar' not in font or not any(axis.axisTag == 'wght' and axis.minValue <= 700 <= axis.maxValue
                                   for axis in font['fvar'].axes):
        raise ValueError('Pinned Noto source does not offer weight 700')
    font = instantiateVariableFont(font, {'wght': 700}, inplace=True, optimize=True)
    font.recalcTimestamp = False
    font['OS/2'].usWeightClass = 700
    font['OS/2'].fsSelection = (font['OS/2'].fsSelection | (1 << 5)) & ~(1 << 6)
    font['head'].macStyle |= 1
    for name_id, value in ((1, 'Almanac Sans'), (2, 'Bold'), (3, 'AlmanacSans700-' + COMMIT[:12]),
                           (4, 'Almanac Sans Bold'), (6, 'AlmanacSans-Bold'),
                           (16, 'Almanac Sans'), (17, 'Bold')):
        for record in list(font['name'].names):
            if record.nameID == name_id:
                font['name'].setName(value, name_id, record.platformID, record.platEncID, record.langID)
    temporary = static.with_suffix('.ttf.tmp')
    font.save(temporary)
    font.close()
    temporary.replace(static)
    cached = {
        'repo': 'https://github.com/google/fonts', 'commit': COMMIT,
        'source_url': SOURCE_URL, 'source_sha256': SOURCE_SHA256, 'source_bytes': variable.stat().st_size,
        'license_id': 'OFL-1.1', 'license_url': LICENSE_URL, 'license_sha256': LICENSE_SHA256,
        'weight': 700, 'family': 'Almanac Sans', 'charset_sha256': chars_hash,
        'static_sha256': sha(static), 'static_bytes': static.stat().st_size,
    }
    manifest_path.write_text(json.dumps(cached, sort_keys=True, indent=2) + '\n', encoding='utf-8')
    return static, cached


def main():
    root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out-dir', type=Path, default=root / 'tools/fonts/almanac')
    args = parser.parse_args()
    static, cached = prepare(root, args.out_dir)
    print(json.dumps({'static': str(static), 'sha256': cached['static_sha256'], 'weight': 700}))


if __name__ == '__main__':
    main()
