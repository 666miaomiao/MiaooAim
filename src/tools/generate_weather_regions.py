#!/usr/bin/env python3
"""Generate the bounded weather location selector from pinned licensed input.

This is an offline administrative-name aid, not a weather-provider location list.
No network, weather credentials, coordinates or provider Location IDs are used.
"""
from __future__ import annotations
import argparse
import base64
import csv
import hashlib
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
VENDOR = ROOT / 'vendor/weather-regions'
OUTPUT = ROOT / 'web/weather_regions.json'
MAX_OUTPUT_BYTES = 200 * 1024


def pinned_inputs(directory=VENDOR):
    manifest = json.loads((directory / 'manifest.json').read_text(encoding='utf-8'))
    if (manifest.get('schema_version') != 1 or manifest.get('license') != 'WTFPL'
            or not re.fullmatch(r'[a-f0-9]{40}', manifest.get('commit', ''))):
        raise ValueError('Unexpected weather-region provenance manifest')
    files = manifest.get('files', [])
    if {item.get('path') for item in files} != {'pca-code.json', 'LICENSE', 'README.md'} or len(files) != 3:
        raise ValueError('Pinned data, license and README are all required')
    for item in files:
        data = (directory / item['path']).read_bytes()
        if len(data) != item['bytes'] or hashlib.sha256(data).hexdigest() != item['sha256']:
            raise ValueError('Pinned weather-region input changed: ' + item['path'])
    return manifest, json.loads((directory / 'pca-code.json').read_bytes())


def transform(source):
    """Preserve all source names and parent links; reject ambiguous structure."""
    if not isinstance(source, list) or not source:
        raise ValueError('Province list is empty or invalid')
    seen = set()

    def node(item, parent, lengths, children):
        if not isinstance(item, dict) or set(item) != ({'code', 'name', 'children'} if children else {'code', 'name'}):
            raise ValueError('Unexpected administrative node fields')
        code, name = item['code'], item['name']
        if (not isinstance(code, str) or not code.isascii() or not code.isdigit()
                or len(code) not in lengths or not code.startswith(parent) or code in seen):
            raise ValueError('Invalid, duplicate or misplaced administrative code')
        if (not isinstance(name, str) or not name.strip() or name != name.strip()
                or any(ord(character) < 32 for character in name)):
            raise ValueError('Invalid administrative name')
        if children and (not isinstance(item['children'], list) or not item['children']):
            raise ValueError('Missing administrative children')
        seen.add(code)
        return {'code': code, 'name': name}

    provinces = []
    for province in source:
        p = node(province, '', {2}, True)
        p['cities'] = []
        for city in province['children']:
            c = node(city, p['code'], {4}, True)
            c['districts'] = []
            for district in city['children']:
                d = node(district, c['code'], {6, 9}, False)
                # A few prefecture-level cities contain township leaves in the
                # upstream three-selector tree; do not relabel them as counties.
                d['level'] = 'county' if len(d['code']) == 6 else 'township'
                c['districts'].append(d)
            p['cities'].append(c)
        provinces.append(p)
    return provinces


def generate(directory=VENDOR):
    manifest, source = pinned_inputs(directory)
    provinces = transform(source)
    cities = [city for province in provinces for city in province['cities']]
    leaves = [district for city in cities for district in city['districts']]
    centres = directory/'centres'
    provenance = json.loads((centres/'manifest.json').read_text(encoding='utf8'))
    for name in ('adcodes.csv','LICENSE'):
        if hashlib.sha256((centres/name).read_bytes()).hexdigest()!=provenance['files'][name]:
            raise ValueError('Modified weather centre input: '+name)
    with (centres/'adcodes.csv').open(encoding='utf-8-sig',newline='') as f:
        points={(r['adcode'][:6],r['name']):(float(r['latitude']),float(r['longitude']))
                for r in csv.DictReader(f) if r['latitude'] and r['longitude']}
    packed=bytearray()
    def varint(v):
        while v>=128:
            packed.append((v&127)|128);v>>=7
        packed.append(v)
    prev=(0,0)
    for node in cities+leaves:
        point=points.get((node['code'].ljust(6,'0'),node['name']))
        if not point or not (0<point[0]<60 and 70<point[1]<140):
            packed.append(0);continue
        xy=tuple(round(v*100) for v in point)
        for axis in (0,1):
            delta=xy[axis]-prev[axis]
            varint((2*delta if delta>=0 else -2*delta-1)+(axis==0))
        prev=xy
    document = {
        'version': 1,
        'source': manifest['repository'] + '/tree/' + manifest['commit'],
        'source_commit': manifest['commit'],
        'license': manifest['license'],
        'data_date': manifest['data_date'],
        'data_release_date': manifest['data_release_date'],
        'upstream_updates': manifest['upstream_updates'],
        'coverage': {
            'provinces': len(provinces), 'cities': len(cities), 'leaves': len(leaves),
            'county_leaves': sum(item['level'] == 'county' for item in leaves),
            'township_leaves': sum(item['level'] == 'township' for item in leaves),
            'excluded': ['HK', 'MO', 'TW'], 'complete_township_or_village_list': False,
        },
        'provinces': provinces,
        'centres': base64.b64encode(packed).decode('ascii'),
        'centres_source': provenance['repository']+'/tree/'+provenance['commit'],
    }
    encoded = (json.dumps(document, ensure_ascii=False, separators=(',', ':')) + '\n').encode('utf-8')
    if len(encoded) > MAX_OUTPUT_BYTES:
        raise ValueError('Weather-region selector exceeds 200 KiB budget')
    return encoded


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true', help='Check the generated asset without modifying it')
    args = parser.parse_args()
    try:
        data = generate()
        if args.check:
            if not OUTPUT.is_file() or OUTPUT.read_bytes() != data:
                print('Weather-region asset is stale; run tools/generate_weather_regions.py', file=sys.stderr)
                return 1
        else:
            OUTPUT.write_bytes(data)
        document = json.loads(data)
        print(json.dumps({'output': OUTPUT.relative_to(ROOT).as_posix(), 'bytes': len(data),
                          'sha256': hashlib.sha256(data).hexdigest(), 'coverage': document['coverage']}, ensure_ascii=True))
        return 0
    except (OSError, ValueError, KeyError, TypeError) as error:
        print('Weather-region generation failed: ' + str(error), file=sys.stderr)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
