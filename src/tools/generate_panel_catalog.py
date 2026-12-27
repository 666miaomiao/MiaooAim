#!/usr/bin/env python3
"""Generate the fixed-ID panel registry and its presentation. Standard library only."""
from __future__ import annotations
import argparse
import html
from itertools import groupby
import json
from pathlib import Path
import re
import sys
if __package__:
    from .epd_sources import source_files
else:
    from epd_sources import source_files

ROOT=Path(__file__).resolve().parents[1]
REPO=ROOT.parent
CATALOG=ROOT/'config/panels.json'
COLORS={'bw':'黑白','bwr':'黑白红','bwy':'黑白黄','bwry':'黑白红黄','e6':'六色','e7':'七色'}
STATES={'primary':'主测','lit':'已点亮','reference':'参考','experimental':'实验','legacy':'旧兼容'}
SIZE_GROUPS=((130,370,'1.3 - 3.7 寸'),(398,398,'3.98 寸'),(420,430,'4.2 - 4.3 寸'),
    (565,750,'5.65 - 7.5 寸'),(970,1020,'9.7 - 10.2 寸'))
CAPS={'EPD_REFRESH_CAP_FAST_BW','EPD_REFRESH_CAP_PARTIAL_BW','EPD_REFRESH_CAP_FAST_COLOR','EPD_REFRESH_CAP_PARTIAL_COLOR'}
IDENT=re.compile(r'^[A-Za-z_]\w*$')

def load_catalog(path=CATALOG):
    data=json.loads(Path(path).read_text(encoding='utf-8'))
    validate(data)
    return data

def validate(data):
    if data.get('schema_version')!=1:raise ValueError('Unsupported panel catalog schema')
    panels=data.get('panels',[])
    if not panels:raise ValueError('Panel catalog is empty')
    ids=[p['id'] for p in panels]
    if len(ids)!=len(set(ids)):raise ValueError('Duplicate panel ID')
    by_id={p['id']:p for p in panels};symbols=[]
    implementation='\n'.join(path.read_text(encoding='utf-8') for path in source_files() if 'generated' not in path.parts)
    definitions=set(re.findall(r'^[A-Za-z_][\w \t*]*?\b([A-Za-z_]\w*)\s*\([^;{}]*\)\s*\{',implementation,re.M))
    data_modes=set(re.findall(r'\bEPD_CMD_DATA_\w+',implementation))
    for p in panels:
        required={'id','enum','enum_aliases','canonical_id','size_hundredths','model','aliases','firmware_name',
            'width','height','has_red','has_yellow','profile','default_busy_idle','busy_probe_0x71','x_offset',
            'mirror_v','optional_refresh_caps','binding','group','validation','validation_note','sources'}
        if not required<=p.keys():raise ValueError(f"Panel {p['id']} missing {required-p.keys()}")
        if type(p['id']) is not int or not 0<=p['id']<data['panel_count']:raise ValueError('ID outside enum range')
        if any(type(p[k]) is not int or p[k]<=0 for k in ('width','height','size_hundredths')) or p['width']%8:raise ValueError('Invalid geometry')
        if p['default_busy_idle'] not in (0,1):raise ValueError('Invalid BUSY default')
        if any(type(p[k]) is not bool for k in ('has_red','has_yellow','busy_probe_0x71','mirror_v')):raise ValueError('Invalid boolean')
        if type(p['x_offset']) is not int or p['x_offset']<0:raise ValueError('Invalid RAM offset')
        if p['group'] not in ('common','reference','legacy') or p['validation'] not in STATES:raise ValueError('Invalid support status')
        canonical=by_id.get(p['canonical_id'])
        if not canonical or canonical['canonical_id']!=canonical['id']:raise ValueError('Dangling or chained canonical ID')
        if p['canonical_id']!=p['id'] and p['group']!='legacy':raise ValueError('Alias must be legacy')
        expected={'bw':['black','white'],'bwr':['black','white','red'],'bwy':['black','white','yellow'],
            'bwry':['black','white','red','yellow'],'e6':['black','white','red','yellow','blue','green'],
            'e7':['black','white','red','yellow','blue','green','orange']}
        profile=p['profile'];family=profile['color_type']
        if family not in expected or profile['inks']!=expected[family] or not profile['id']:raise ValueError('Contradictory ink profile')
        if p['has_red']!=('red' in profile['inks']) or p['has_yellow']!=('yellow' in profile['inks']):raise ValueError('Contradictory color planes')
        if set(p['optional_refresh_caps'])-CAPS:raise ValueError('Unknown refresh capability')
        if set(p['binding'])!={'data_mode','init','refresh','cursor_home'}:raise ValueError('Incomplete driver binding')
        if p['binding']['data_mode'] not in data_modes or any(p['binding'][k] not in definitions for k in ('init','refresh','cursor_home')):raise ValueError('Dangling driver binding')
        for symbol in [p['enum'],*p['enum_aliases'],*p['binding'].values()]:
            if not IDENT.fullmatch(symbol):raise ValueError('Invalid C identifier')
        symbols.extend([p['enum'],*p['enum_aliases']])
        if not p['model'] or not p['aliases'] or not p['sources']:raise ValueError('Missing model/provenance')
        drivers=p.get('drivers')
        if not isinstance(drivers,list) or not drivers or not all(isinstance(d,str) and d.strip()==d and d and ',' not in d for d in drivers):
            raise ValueError(f"Invalid driver filters for ID {p['id']}")
        if len(set(drivers))!=len(drivers):
            raise ValueError(f"Duplicate driver filter for ID {p['id']}")
        if 'display_model' in p and (not isinstance(p['display_model'],str) or not p['display_model'].strip()):raise ValueError('Invalid display model')
        if 'grayscale_sample' in p:
            sample=p['grayscale_sample']
            if not isinstance(sample,str) or not sample.strip() or not any(sample in name for name in p['aliases']):
                raise ValueError('Grayscale sample must identify a listed panel alias')
        for source in p['sources']:
            if not source.startswith(('https://','http://')) and not (REPO/source).is_file():raise ValueError(f'Missing source: {source}')
    if len(symbols)!=len(set(symbols)):raise ValueError('Duplicate enum or alias symbol')

def inch(p):
    value=p['size_hundredths'];return f'{value//100}.{value%100:02d}'.rstrip('0').rstrip('.')

def sort_key(p):
    return (p['size_hundredths'],p['id'])

def visible_panels(data):
    return sorted((p for p in data['panels'] if p['id']==p['canonical_id']),key=sort_key)

def size_group(p):
    for lower,upper,name in SIZE_GROUPS:
        if lower<=p['size_hundredths']<=upper:return name
    return f'{inch(p)} 寸'

def display_model(p):
    # Presentation only. Preserve the technical model, firmware name and
    # validation record used by drivers, status responses and documentation.
    return p.get('display_model',p['model'])

def grayscale_label(p, model):
    sample = p.get('grayscale_sample')
    if not sample:
        return model
    if sample not in model:
        model = f"{model} / {sample}"
    return f"{model}（灰阶可用）"

def label(p):
    return f"{inch(p)} 寸 | {COLORS[p['profile']['color_type']]} | {grayscale_label(p, display_model(p))} | {p['width']}×{p['height']}"

def cstr(value):return json.dumps(value,ensure_ascii=False)
def boolean(value):return 'true' if value else 'false'

def c_specs(data):
    lines=['/* Generated from config/panels.json. Do not edit. */']
    lines += [f'static esp_err_t {name}(void);' for name in sorted({p['binding'][k] for p in data['panels'] for k in ('init','refresh','cursor_home')})]
    lines += ['','static const epd_panel_desc_t s_specs[EPD_PANEL_COUNT] = {']
    for p in sorted(data['panels'],key=lambda p:p['id']):
        b=p['binding'];caps=' | '.join(p['optional_refresh_caps']) or '0'
        lines.append(f"    [{p['enum']}] = {{ {p['width']}, {p['height']}, {boolean(p['has_red'])}, {p['default_busy_idle']}, {boolean(p['busy_probe_0x71'])}, {b['data_mode']}, {cstr(p['firmware_name'])}, {b['init']}, {b['refresh']}, {b['cursor_home']}, .x_offset = {p['x_offset']}, .mirror_v = {boolean(p['mirror_v'])}, .has_yellow = {boolean(p['has_yellow'])}, .optional_refresh_caps = {caps} }},")
    lines+=['};','','static const epd_image_profile_t s_image_profiles[EPD_PANEL_COUNT] = {']
    for p in sorted(data['panels'],key=lambda p:p['id']):
        f=p['profile'];lines.append(f"    [{p['enum']}] = {{ {p['width']}, {p['height']}, {cstr(f['id'])}, {cstr(f['color_type'])}, {boolean(p['has_red'])}, {boolean(p['has_yellow'])} }},")
    lines+=['};',''];return '\n'.join(lines)

def c_ids(data):
    lines=['/* Generated fixed persisted IDs. Reserved holes are intentional. */']
    for p in sorted(data['panels'],key=lambda p:p['id']):
        lines.append(f"    {p['enum']} = {p['id']},")
        lines.extend(f"    {alias} = {p['enum']}, /* source compatibility */" for alias in p['enum_aliases'])
    lines += [f"    EPD_PANEL_COUNT = {data['panel_count']}",''];return '\n'.join(lines)

def c_features(data):
    lines=['/* Generated capability helpers; no runtime table or ABI added. */']
    for name,families in [('epd_panel_uses_el073tf1_encoding',None),('epd_panel_has_full_color',{'e6','e7'}),('epd_panel_has_seven_color',{'e7'})]:
        items=[p['enum'] for p in data['panels'] if (p['id']==54 if families is None else p['profile']['color_type'] in families)]
        lines += [f'static inline bool {name}(epd_panel_t panel)','{','    return '+' ||\n           '.join('panel == '+item for item in items)+';','}','']
    return '\n'.join(lines)

def options(data):
    lines=['                  <!-- BEGIN GENERATED PANEL OPTIONS -->']
    for name,panels in groupby(visible_panels(data),key=size_group):
        lines.append(f'                  <optgroup label="{name}">')
        for p in panels:
            info={'id':p['id'],'aliases':p['aliases'],'note':p['validation_note'],'sources':p['sources']}
            attrs=f'value="{p["id"]}" data-busy-idle="{p["default_busy_idle"]}" data-panel-info="{html.escape(json.dumps(info,ensure_ascii=False,separators=(",",":")),quote=True)}"'
            drivers=html.escape(','.join(p['drivers']),quote=True)
            sizes=','.join(str(n) for n in [p['size_hundredths'],*p['size_aliases']])
            attrs+=f' data-drivers="{drivers}" data-sizes="{sizes}" data-ink="{p["profile"]["color_type"]}"'
            if p['id'] in data['retail_ids']:attrs+=' data-retail'
            if p['id']==0:attrs+=' selected'
            lines.append(f'                    <option {attrs}>{html.escape(label(p))}</option>')
        lines.append('                  </optgroup>')
    lines+=['                  <!-- END GENERATED PANEL OPTIONS -->'];return '\n'.join(lines)

def source_edition():
    edition=(ROOT/'config/edition.txt').read_text(encoding='utf-8').strip()
    if edition not in ('msp42','all'):
        raise ValueError('Unsupported config/edition.txt')
    return edition

def presets(data, edition='all'):
    if edition not in ('msp42','all'):
        raise ValueError('Unknown panel preset edition')
    panels=[p for p in visible_panels(data) if edition=='all' or p['size_hundredths']==420]
    lines=['    # BEGIN GENERATED PANEL PRESETS','    choice MIAOOAIM_PANEL_PRESET','        prompt "Default screen model"','        default MIAOOAIM_PANEL_0',
        '        help','            Fixed IDs match the device Web selector. NVS selection remains authoritative.']
    for p in panels:
        text=f"{inch(p)} inch {grayscale_label(p, p['model'])} {p['width']}x{p['height']} {p['profile']['color_type'].upper()} (ID {p['id']})"
        lines += [f"        config MIAOOAIM_PANEL_{p['id']}",f'            bool {json.dumps(text,ensure_ascii=False)}']
    if edition=='all':
        lines += ['        config MIAOOAIM_PANEL_CUSTOM','            bool "Other supported panel ID"']
    lines += ['    endchoice','']
    if edition=='all':
        lines += ['    config MIAOOAIM_CUSTOM_PANEL_ID','        int "Other panel ID"','        depends on MIAOOAIM_PANEL_CUSTOM',
                  f'        range 0 {data["panel_count"]-1}','        default 0','']
    lines += ['    config MIAOOAIM_DEFAULT_PANEL_ID','        int']
    for p in panels:
        lines.append(f"        default {p['id']} if MIAOOAIM_PANEL_{p['id']}")
    if edition=='all':
        lines.append('        default MIAOOAIM_CUSTOM_PANEL_ID if MIAOOAIM_PANEL_CUSTOM')
    lines += ['    # END GENERATED PANEL PRESETS','']
    return '\n'.join(lines)

def status_records(data):
    by_id={p['id']:p for p in data['panels']};out=[]
    for p in sorted(data['panels'],key=lambda p:p['id']):
        c=by_id[p['canonical_id']]
        out.append(dict(panel=p['id'],panel_width=c['width'],panel_height=c['height'],panel_name=c['firmware_name'],epd_ready=True,
            panel_has_red=c['has_red'],panel_has_yellow=c['has_yellow'],image_profile=c['profile']))
    return out

def matrix(data):
    lines=['# 屏幕支持矩阵','','<!-- Generated from src/config/panels.json. Do not edit this table. -->',
        '全部屏幕按尺寸数值从小到大排列，同尺寸按固定 ID 排列；排列顺序不改变设备配置中的 ID。',
        '“已点亮”表示对应样屏有真实出图反馈；画质、残影、长期稳定性及批次限制见各条说明。',
        '主机回归通过仅证明软件行为；实际颜色、清晰度、BUSY 和电气兼容性仍以对应适配记录为准。','',
        '| ID | 尺寸 | 颜色 | 型号／控制器 | 分辨率 | 状态 | 默认 BUSY 空闲 | 说明与资料 |',
        '|---:|---:|---|---|---|---|---:|---|']
    for p in sorted(data['panels'],key=sort_key):
        refs='、'.join(f'[{Path(s).name}]({s[5:] if s.startswith("docs/") else "../"+s if not s.startswith(("http://","https://")) else s})' for s in p['sources'])
        lines.append(f"| {p['id']} | {inch(p)} | {COLORS[p['profile']['color_type']]} | {p['model']} | {p['width']}×{p['height']} | {STATES[p['validation']]} | {p['default_busy_idle']} | {p['validation_note']} {refs} |")
    lines += ['','生成与维护流程见 [驱动维护说明](epd-maintenance.md)。',''];return '\n'.join(lines)

def replace_block(text,begin,end,replacement,fallback=None):
    if begin in text:
        a=text.index(begin);b=text.index(end,a)+len(end)
        # Markers are matched without indentation, so consume their line prefix.
        a=text.rfind('\n',0,a)+1
        return text[:a]+replacement.rstrip('\n')+text[b:]
    if fallback:
        out,n=re.subn(fallback,lambda m:replacement,text,count=1,flags=re.S)
        if n==1:return out
    raise ValueError(f'Missing generated block {begin}')

def outputs(data):
    out={ROOT/'main/epd/generated/panel_specs.inc':c_specs(data),ROOT/'main/epd/generated/panel_ids.inc':c_ids(data),
        ROOT/'main/epd/generated/panel_features.inc':c_features(data),
        ROOT/'config/panel_profiles.json':json.dumps(status_records(data),ensure_ascii=False,indent=2)+'\n',
        REPO/'docs/supported-panels.md':matrix(data)}
    page=ROOT/'web/config.html';text=page.read_text(encoding='utf-8')
    if '<!-- BEGIN GENERATED PANEL OPTIONS -->' in text:
        text=replace_block(text,'<!-- BEGIN GENERATED PANEL OPTIONS -->','<!-- END GENERATED PANEL OPTIONS -->',options(data))
    else:
        text,n=re.subn(r'(?<=<select id="pnPanel">)\s*[\s\S]*?(?=\s*</select>)','\n'+options(data)+'\n                ',text,count=1)
        if n!=1:raise ValueError('Missing panel selector')
    out[page]=text
    retail=data['retail_ids']
    if not retail or len(set(retail))!=len(retail) or not set(retail)<={p['id'] for p in visible_panels(data)}:
        raise ValueError('Invalid retail panel IDs')
    kconfig=ROOT/'main/Kconfig.projbuild';text=kconfig.read_text(encoding='utf-8')
    out[kconfig]=replace_block(text,'# BEGIN GENERATED PANEL PRESETS','# END GENERATED PANEL PRESETS',presets(data, source_edition()),
        r'    choice MIAOOAIM_PANEL_PRESET\b.*?(?=    choice MIAOOAIM_BUSY_PRESET)')
    header=ROOT/'main/epd.h';text=header.read_text(encoding='utf-8')
    text,n=re.subn(r'typedef enum \{.*?\} epd_panel_t;', 'typedef enum {\n#include "epd/generated/panel_ids.inc"\n} epd_panel_t;',text,count=1,flags=re.S)
    if n!=1:raise ValueError('Missing epd_panel_t')
    start=text.find('static inline bool epd_panel_uses_el073tf1_encoding(')
    if start>=0:
        end=text.index('typedef enum {',start)
        text=text[:start]+'#include "epd/generated/panel_features.inc"\n\n'+text[end:]
    out[header]=text
    # Keep standalone browser/Worker/Node processors dependency-free. These
    # small generated tables have one maintenance source, not another request.
    special={p['id']:[p['profile']['id'],p['profile']['color_type']]
             for p in data['panels'] if p['profile']['id'] not in
             ('mono-v1','coverage-three-v1','coverage-four-v1')}
    families={p['id']:p['profile']['color_type'] for p in data['panels']
              if p['profile']['color_type'] in ('e6','e7')}
    for name,constant,records in [('image_processor.js','MSP_PANEL_PROFILES',special),
                                  ('ui.js','MSP_PANEL_FAMILIES',families)]:
        path=ROOT/'web'/name
        block='// BEGIN GENERATED PANEL CAPABILITIES\nconst '+constant+' = '+json.dumps(records,sort_keys=True,separators=(',',':'))+';\n// END GENERATED PANEL CAPABILITIES'
        out[path]=replace_block(path.read_text(encoding='utf-8'),
            '// BEGIN GENERATED PANEL CAPABILITIES','// END GENERATED PANEL CAPABILITIES',block)
    return out

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--check',action='store_true');args=parser.parse_args()
    try:
        data=load_catalog();stale=[];edition=source_edition()
        for path,text in outputs(data).items():
            if not path.resolve().is_relative_to(REPO) or path.is_symlink():
                raise ValueError(f'Unsafe generated path: {path}')
            if path.exists() and path.read_text(encoding='utf-8')==text:continue
            stale.append(path.relative_to(REPO).as_posix())
            if not args.check:path.parent.mkdir(parents=True,exist_ok=True);path.write_text(text,encoding='utf-8',newline='\n')
        if args.check and stale:raise ValueError('Stale generated panel files: '+', '.join(stale)+'; run python src/tools/generate_panel_catalog.py')
        print(f"{'PASS' if args.check else 'Generated'} {len(data['panels'])} fixed-ID records, {edition} {sum(1 for p in visible_panels(data) if edition=='all' or p['size_hundredths']==420)} selectable models; {len(stale)} files {'stale' if args.check else 'updated'}")
    except (ValueError,KeyError,TypeError) as error:print(str(error),file=sys.stderr);return 1
    return 0

if __name__=='__main__':raise SystemExit(main())
