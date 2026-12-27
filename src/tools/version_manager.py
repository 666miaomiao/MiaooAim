"""Manage the checkout's firmware identity, release notes and version summaries."""
import argparse
import json
import os
from pathlib import Path
import re
import sys
import tempfile


def parse_version(value):
    """Return canonical major, minor and patch as integers within the device ABI."""
    if not isinstance(value, str) or not re.fullmatch(r'[1-9][0-9]?(?:\.(?:0|[1-9][0-9]?)){2}', value):
        raise ValueError('Expected major.minor.patch (major 1..99, minor/patch 0..99, no leading zeros)')
    return tuple(map(int, value.split('.')))


def build_number(version, edition):
    major, minor, patch = parse_version(version)
    bases = {'official': 100000000, 'community': 200000001}
    if edition not in bases:
        raise ValueError('Unknown distribution')
    return bases[edition] + major * 1000000 + minor * 10000 + patch * 100


def _unique(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError('Duplicate manifest key: ' + key)
        result[key] = value
    return result


def parse_manifest(raw):
    data = json.loads(raw, object_pairs_hook=_unique)
    if not isinstance(data, dict) or set(data) != {'version', 'stable', 'changes'}:
        raise ValueError('version.json requires exactly version, stable and changes')
    if parse_version(data['version']) < parse_version(data['stable']):
        raise ValueError('Source version cannot be older than the stable release')
    notes = data['changes']
    if not isinstance(notes, list) or not notes or any(
            not isinstance(n, str) or not n.strip() or n.strip() != n or
            len(n.splitlines()) != 1 or '<!--' in n or '\x00' in n for n in notes):
        raise ValueError('changes must contain non-empty single-line release notes')
    return data


def read_manifest(root):
    path = Path(root) / 'version.json'
    if path.is_symlink() or not path.is_file():
        raise ValueError('Missing or invalid version.json')
    return parse_manifest(path.read_bytes())



def release_tag(data, requested=None):
    base = 'v' + data['version']
    tag = base if requested is None else requested
    if not re.fullmatch(re.escape(base) + r'(?:-(?:alpha|beta|rc)\.[1-9][0-9]*)?', tag):
        raise ValueError('Tag must match ' + base + ' with an optional -alpha.N, -beta.N or -rc.N')
    return tag


def summary(data):
    return {**data, 'official': build_number(data['version'], 'official'),
            'community': build_number(data['version'], 'community'),
            'published': data['version'] == data['stable']}


def release_notes(data, tag=None):
    label = release_tag(data, tag)
    changes = '\n'.join('- ' + line for line in data['changes'])
    v = data['version']
    return f"""## MiaooAim {label}

{changes}

| 固件 / Edition | 构建号 / Build | 更新 / Updates |
| --- | --- | --- |
| 4.2 寸官方版 / Official | `{build_number(v, 'official')}` | 受支持的 4.2 寸面板可用 OTA |
| 融合版 / Community | `{build_number(v, 'community')}` | 仅 USB / USB only |

每份全量 BIN 为 16 MiB。请按 `SHA256SUMS` 校验，选一份与设备匹配的镜像。
从 `0x0` 写入会清空配置、图库和画布，已有设备请先备份。请勿把全量固件上传到 OTA 页面。

Verify the selected USB image against `SHA256SUMS`. Full flashing erases user data.
Both editions report a device digest for daily usage counts after Wi-Fi and time sync.
两款固件联网校时后均会发送用于按日去重的设备摘要。商用需另行取得授权。
"""


START = '<!-- miaooaim:version -->'
END = '<!-- /miaooaim:version -->'


def community_tree(root):
    return (root / 'src/config/edition.txt').is_file()


def blocks(root, data):
    v, stable = data['version'], data['stable']
    a, b = build_number(v, 'official'), build_number(v, 'community')
    current = v == stable
    status = '正式版' if current else '候选版'
    log = '\n'.join('- ' + item for item in data['changes'])
    if community_tree(root):
        return {
            'README.md': (f'`main` builds **v{v}** for USB installation (build `{b}`).'
                          if current else f'`main` builds **v{v} for development** (USB build `{b}`). '
                          f'The latest published firmware is **v{stable}**.'),
            'README.zh-CN.md': f'`main` 编译得到**融合版 v{v} {status}**，构建号 `{b}`，仅通过 USB 更新。'
                               + ('' if current else f'当前正式版是 **v{stable}**。'),
            'docs/CHANGELOG.md': f'## v{v} {status}\n\n{log}',
        }
    return {
        'README.md': f'官方{status}的配置日志应显示 `MSP panels=msp42 OTA=msp42 version={v} build={a}`。\n\n'
                     f'融合版的配置日志应包含 `update=USB version={v} build={b}`。'
                     f'对外下载的正式版为 [v{stable}](release/README.md)。',
        'CHANGELOG.md': f'**{v} {status}**　官方版 `{a}`，融合版 `{b}`。\n\n{log}',
    }


def document_edits(root, data, previous=None):
    edits = {}
    for name, content in blocks(root, data).items():
        path = root / name
        if path.is_symlink() or not path.resolve().is_relative_to(root.resolve()):
            raise ValueError('Unexpected document path: ' + name)
        raw = path.read_bytes()
        nl = '\r\n' if b'\r\n' in raw else '\n'
        text = raw.decode('utf-8')
        if text.count(START) != 1 or text.count(END) != 1 or text.index(START) >= text.index(END):
            raise ValueError('Expected one managed version section in ' + name)
        prefix, rest = text.split(START)
        _, suffix = rest.split(END)
        # Keep an approved release in the history when a new cycle starts.
        if (previous and name.endswith('CHANGELOG.md') and
                previous['version'] == previous['stable'] != data['version']):
            version = previous['version']
            if not re.search(r'^## v?' + re.escape(version) + r'(?:\s|$)', suffix, re.M):
                notes = nl.join('- ' + line for line in previous['changes'])
                suffix = f'{nl}{nl}## v{version} 正式版{nl}{nl}{notes}' + suffix
        changed = prefix + START + nl + content.replace('\n', nl) + nl + END + suffix
        if changed != text:
            edits[path] = changed.encode('utf-8')
    return edits


def write_edits(edits):
    """Validate every destination before replacing files, never stage any edits."""
    pending = {}
    try:
        for path, raw in edits.items():
            if path.is_symlink() or not path.is_file():
                raise ValueError(f'Expected a regular file: {path}')
            with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as handle:
                pending[path] = Path(handle.name)
                handle.write(raw)
            pending[path].chmod(path.stat().st_mode)
        for path, tmp in pending.items():
            os.replace(tmp, path)
    finally:
        for tmp in pending.values():
            tmp.unlink(missing_ok=True)


def synchronize(root, data, peer=None, check=False):
    roots = [root]
    if peer is not None:
        if community_tree(root) or not community_tree(peer) or peer.resolve() == root.resolve():
            raise ValueError('--community must point from the official project to a separate community checkout')
        if (peer / 'src/config/edition.txt').read_text(encoding='utf-8').strip() != 'all':
            raise ValueError('Expected the unrestricted community source tree')
        roots.append(peer)
    edits = {}
    for folder in roots:
        existing = read_manifest(folder)
        if existing != data:
            if parse_version(existing['version']) > parse_version(data['version']):
                raise ValueError('Refusing to roll back the development version')
            if existing['stable'] != data['stable']:
                raise ValueError('Stable release differs between checkouts. Verify the release before proceeding.')
            edits[folder / 'version.json'] = canonical(data)
        edits.update(document_edits(folder, data, existing))
    if check and edits:
        raise ValueError('Version drift. Run sync for: ' + ', '.join(str(k) for k in edits))
    if not check:
        write_edits(edits)
    return edits


def canonical(data):
    return (json.dumps(data, ensure_ascii=False, indent=2) + '\n').encode('utf-8')


def main(argv=None):
    tool = Path(__file__).resolve()
    root = tool.parents[2] if tool.parent.parent.name == 'src' and (tool.parents[2] / 'src/config/edition.txt').is_file() else tool.parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='action', required=True)
    commands.add_parser('show')
    commands.add_parser('notes').add_argument('--tag')
    for action in ('check', 'sync', 'set'):
        cmd = commands.add_parser(action)
        cmd.add_argument('--community', type=Path, help='Also verify or synchronize a community checkout')
        if action == 'set':
            cmd.add_argument('version')
            cmd.add_argument('--change', action='append', required=True, help='Public changelog entry, repeatable')
        if action == 'check':
            cmd.add_argument('--tag')
    args = parser.parse_args(argv)
    data = read_manifest(root)
    if args.action == 'notes':
        print(release_notes(data, args.tag), end='')
        return
    if args.action == 'set':
        if parse_version(args.version) <= parse_version(data['version']):
            raise ValueError('The next version must increase. To revise pending notes edit version.json and run sync.')
        data = parse_manifest(canonical(dict(data, version=args.version, changes=args.change)))
    if args.action != 'show':
        if args.action == 'check':
            release_tag(data, args.tag)
        edits = synchronize(root, data, args.community, check=args.action == 'check')
        for path in edits:
            print('Updated', path)
    print(json.dumps(summary(data), ensure_ascii=False, indent=2))


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError) as exc:
        sys.exit('Version error: ' + str(exc))
