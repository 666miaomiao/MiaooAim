"""Semantic panel checks shared by documentation and host validation."""
import json
from pathlib import Path
import subprocess
import sys
if __package__:
    from .generate_panel_catalog import load_catalog, status_records, visible_panels
else:
    from generate_panel_catalog import load_catalog, status_records, visible_panels

ROOT=Path(__file__).resolve().parents[1]

def check_panel_catalog(failures):
    def check(ok,message):
        print(('OK  ' if ok else 'ERR ')+message)
        if not ok:failures.append(message)
    try:
        data=load_catalog()
        result=subprocess.run([sys.executable,str(ROOT/'tools/generate_panel_catalog.py'),'--check'],capture_output=True,text=True,encoding='utf-8')
        check(result.returncode==0,'panel catalog generated files are current')
        if result.returncode:failures.append(result.stderr.strip())
        fixture=json.loads((ROOT/'test/epd/fixtures/panel-ids-2.3.8.json').read_text(encoding='utf-8'))
        symbols={name:p['id'] for p in data['panels'] for name in [p['enum'],*p['enum_aliases']]}
        check(all(symbols.get(name)==value for name,value in fixture['symbols'].items()),'persisted panel enum IDs and source aliases are unchanged')
        check(data['panel_count']>=fixture['panel_count'],'frozen panel ID range is retained; new IDs are appended')
        actual={p['panel']:p for p in status_records(data)}
        check(all(actual.get(p['panel'])==p for p in fixture['profiles']),'all frozen panel names, geometry, profiles and ink capabilities are unchanged')
        by_id={p['id']:p for p in data['panels']}
        check(by_id[39]['canonical_id']==38 and by_id[39]['group']=='legacy','legacy ID39 remains canonical ID38 without duplicate UI entry')
        check(len(visible_panels(data))==len({p['canonical_id'] for p in data['panels']}),'each canonical panel remains selectable once')
        profiles=json.loads((ROOT/'config/panel_profiles.json').read_text(encoding='utf-8'))
        check(profiles==status_records(data),'public panel inventory matches the firmware catalog')
        check((ROOT.parent/'docs/supported-panels.md').is_file() and (ROOT.parent/'docs/epd-maintenance.md').is_file(),'panel matrix and maintenance entry exist')
    except (ValueError,KeyError,TypeError,OSError) as error:
        check(False,'panel catalog validation: '+str(error))
