#!/usr/bin/env python3
"""Prepare the audited upstream DHCP fix in the build tree; never edit the installed SDK."""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import re

ROOT=Path(__file__).resolve().parents[1]
PATCH=ROOT/'vendor/patches/esp-idf-5.5-dhcp-bounds.patch'
MANIFEST=ROOT/'vendor/patches/esp-idf-dhcp.json'
SOURCE=Path('components/lwip/apps/dhcpserver/dhcpserver.c')
# The accepted parser fingerprint depends on these preprocessor values as well
# as its function body. Keep them tied to the audited upstream implementation.
PARSER_CONSTANTS={
    'DHCP_OPTION_PAD':0,'DHCP_OPTION_END':255,'DHCP_OPTION_MSG_TYPE':53,
    'DHCP_OPTION_REQ_IPADDR':50,'DHCPDISCOVER':1,'DHCPREQUEST':3,
    'DHCPDECLINE':4,'DHCPRELEASE':7,'DHCPS_STATE_OFFER':1,
    'DHCPS_STATE_DECLINE':2,'DHCPS_STATE_ACK':3,'DHCPS_STATE_NAK':4,
    'DHCPS_STATE_IDLE':5,'DHCPS_STATE_RELEASE':6,'DHCPS_DEBUG':0,
}


def digest(text):return hashlib.sha256(text.encode('utf-8')).hexdigest()


def apply_patch(source,patch):
    lines=source.splitlines(keepends=True);result=[];cursor=0
    patches=patch.splitlines(keepends=True);i=0;hunks=0
    while i<len(patches):
        match=re.match(r'@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@',patches[i])
        if not match:i+=1;continue
        start=int(match[1])-1;old_count=int(match[2] or 1);new_count=int(match[4] or 1)
        if start<cursor:raise ValueError('Overlapping patch hunks')
        result.extend(lines[cursor:start]);cursor=start;i+=1;old_seen=new_seen=0
        while i<len(patches) and not patches[i].startswith(('@@ ','diff --git ','-- ')):
            line=patches[i]
            if line[:1] not in (' ','+','-'):break
            text=line[1:]
            if line[0] in (' ','-'):
                if cursor>=len(lines) or lines[cursor]!=text:raise ValueError('Upstream patch context mismatch')
                cursor+=1;old_seen+=1
            if line[0] in (' ','+'):result.append(text);new_seen+=1
            i+=1
        if (old_seen,new_seen)!=(old_count,new_count):raise ValueError('Incomplete upstream patch')
        hunks+=1
    if not hunks:raise ValueError('Patch has no hunks')
    result.extend(lines[cursor:]);return ''.join(result)


def parser_body(source):
    start=source.index('static u8_t parse_options(')
    brace=source.index('{',start);depth=1
    tokens=re.compile(r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]')
    for match in tokens.finditer(source,brace+1):
        if match[0]=='{':depth+=1
        elif match[0]=='}':
            depth-=1
            if not depth:return source[start:match.end()]
    raise ValueError('Unclosed DHCP parser')


def parser_definitions(source):
    """Validate and return the actual audited parser constants for host fixtures."""
    uncommented=re.sub(r'/\*[\s\S]*?\*/|//[^\n]*',
                       lambda match:'\n'*match[0].count('\n'),source)
    definitions=[]
    for name,expected in PARSER_CONSTANTS.items():
        values=re.findall(r'^\s*#\s*define[ \t]+'+name+r'[ \t]+([^\r\n]+)',
                          uncommented,re.MULTILINE)
        removed=re.search(r'^\s*#\s*undef[ \t]+'+name+r'\b',uncommented,re.MULTILINE)
        if len(values)!=1 or removed or values[0].strip()!=str(expected):
            raise ValueError('Unrecognized DHCP parser constant: '+name)
        definitions.append('#define '+name+' '+values[0].strip())
    return '\n'.join(definitions)+'\n'


def prepare(idf,output=None):
    source=(Path(idf)/SOURCE).read_text(encoding='utf-8')
    manifest=json.loads(MANIFEST.read_text(encoding='utf-8'))
    patch=PATCH.read_text(encoding='utf-8')
    if digest(patch)!=manifest['patch_sha256']:raise ValueError('DHCP patch digest mismatch')
    if digest(source)==manifest['source_sha256']:
        fixed=apply_patch(source,patch)
        if digest(fixed)!=manifest['fixed_sha256']:raise ValueError('Patched DHCP source digest mismatch')
        action='project-overlay'
    elif digest(parser_body(source))==manifest['parser_sha256']:
        fixed=source;action='sdk-already-fixed'
    else:
        raise ValueError('Unrecognized DHCP source: review this SDK against GHSA-g764-gwc3-75m5 before building')
    parser_definitions(fixed)
    if output is not None and action=='project-overlay':
        path=Path(output).resolve()
        if path.name != 'dhcpserver.c' or path.parent.name != 'msp-sdk-fixes':
            raise ValueError('Output must be the dedicated build/msp-sdk-fixes/dhcpserver.c artifact')
        if path==(Path(idf)/SOURCE).resolve() or path.is_relative_to(Path(idf).resolve()):
            raise ValueError('Refusing to write into the installed SDK')
        path.parent.mkdir(parents=True,exist_ok=True)
        if not path.exists() or path.read_text(encoding='utf-8')!=fixed:path.write_text(fixed,encoding='utf-8',newline='\n')
    return action,fixed


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--idf',required=True);parser.add_argument('--output')
    args=parser.parse_args()
    try:
        action,_=prepare(args.idf,args.output);print(action);return 0
    except (OSError,ValueError,KeyError) as error:print('SDK security check failed: '+str(error));return 1


if __name__=='__main__':raise SystemExit(main())
