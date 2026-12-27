"""Compare fake-hardware traces with frozen legacy and explicitly added baselines."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
BASELINE = ROOT / 'test/epd/fixtures/compatibility-2.3.8.json'
EXTENSIONS = (ROOT / 'test/epd/fixtures/compatibility-hink-e0583a51.json',
              ROOT / 'test/epd/fixtures/compatibility-el057td1.json',
              ROOT / 'test/epd/fixtures/compatibility-fpc-c001.json',
              ROOT / 'test/epd/fixtures/compatibility-miaoyue-ssd1677.json',
              ROOT / 'test/epd/fixtures/compatibility-hink-small-20261103.json',
              ROOT / 'test/epd/fixtures/compatibility-yms037-bwr.json',
              ROOT / 'test/epd/fixtures/compatibility-e029a01.json')
P426_REVISION = ROOT / 'test/epd/fixtures/compatibility-p426010-partial.json'
E037_REVISION = ROOT / 'test/epd/fixtures/compatibility-hink-e037a16-new-only.json'
CIRCLED_REVISION = ROOT / 'test/epd/fixtures/compatibility-circled-fixes-20261104.json'

def trace_key(record):
    return record['id'],record['adapter'],record['operation']

def expected_traces():
    # Keep the pre-reorganization file intact. A newly supported panel gets
    # its own fixture; it cannot replace an existing panel/adapter/operation.
    records=json.loads(BASELINE.read_text(encoding='utf-8'))
    keys={trace_key(record) for record in records}
    if len(keys)!=len(records):
        raise ValueError('Duplicate legacy compatibility cases')
    for path in EXTENSIONS:
        extension=json.loads(path.read_text(encoding='utf-8'))
        for record in extension:
            key=trace_key(record)
            if key in keys:
                raise ValueError(f'Extension overwrites a frozen case: {key}')
            keys.add(key);records.append(record)
    # Explicit ID8 upgrade: preserve the frozen preimage and require a complete
    # exact replacement. No ignored fields or blanket exclusions for a panel.
    revision=json.loads(P426_REVISION.read_text(encoding='utf-8'))
    by_key={trace_key(record):record for record in records}
    changed=set()
    for item in revision['changes']:
        before,after=item['before'],item['after'];key=trace_key(before)
        if key not in {(8,0,0),(8,0,1),(8,0,2)} or key in changed or trace_key(after)!=key:
            raise ValueError('Unexpected P426010 revision key')
        if by_key.get(key)!=before:
            raise ValueError('P426010 frozen preimage changed')
        by_key[key]=after;changed.add(key)
    if changed!={(8,0,0),(8,0,1),(8,0,2)}:
        raise ValueError('P426010 revision must cover all three entry paths')
    # ID65 changes only CDI DDX (D7 -> F7). Preserve its original frozen
    # preimage, and do not permit timing/geometry/capability changes here.
    revision=json.loads(E037_REVISION.read_text(encoding='utf-8'))
    changed=set()
    for item in revision['changes']:
        before,after=item['before'],item['after'];key=trace_key(before)
        if key not in {(65,0,0),(65,0,1),(65,0,2)} or key in changed or trace_key(after)!=key:
            raise ValueError('Unexpected E037A16 revision key')
        if by_key.get(key)!=before:
            raise ValueError('E037A16 frozen preimage changed')
        if before.keys()!=after.keys() or any(before[k]!=after[k] for k in before if k!='spi_hash'):
            raise ValueError('E037A16 NEW-only revision must change only SPI bytes')
        if before['spi_hash']==after['spi_hash']:
            raise ValueError('E037A16 revision must contain the CDI change')
        by_key[key]=after;changed.add(key)
    if changed!={(65,0,0),(65,0,1),(65,0,2)}:
        raise ValueError('E037A16 revision must cover all three entry paths')
    # Correct reviewed legacy behavior without rewriting its frozen preimage.
    # Only the eight requested IDs may change wire/phase/timing observations.
    allowed={(panel,0,op) for panel in (14,15,16,17,18,25,47,50) for op in range(3)}
    stable={'id','adapter','operation','width','height','busy_idle','caps','profile','color_type','result','complete'}
    changed=set()
    for item in json.loads(CIRCLED_REVISION.read_text(encoding='utf-8'))['changes']:
        before,after=item['before'],item['after'];key=trace_key(before)
        if key not in allowed or key in changed or trace_key(after)!=key:
            raise ValueError('Unexpected circled-panel revision key')
        if by_key.get(key)!=before:
            raise ValueError('Circled-panel frozen preimage changed')
        if before.keys()!=after.keys() or any(before[field]!=after[field] for field in stable):
            raise ValueError('Circled-panel revision changed identity/capabilities/results')
        by_key[key]=after;changed.add(key)
    if changed!=allowed:
        raise ValueError('Circled-panel revision must cover exactly eight panels and three entry paths')
    changed=set()
    for item in json.loads((BASELINE.parent/'compatibility-hink-e0583a51-clean-full.json').read_text(encoding='utf-8'))['changes']:
        before,after=item['before'],item['after']
        key=trace_key(before)
        if key not in {(61,0,0),(61,0,1)} or key in changed or by_key[key]!=before or trace_key(after)!=key:
            raise ValueError('Unexpected ID61 cleaning revision')
        if before['refreshes']!=1 or after['refreshes']!=3 or any(before[k]!=after[k] for k in stable):
            raise ValueError('ID61 cleaning must change only the full-refresh sequence')
        by_key[key]=after;changed.add(key)
    if changed!={(61,0,0),(61,0,1)}:
        raise ValueError('ID61 cleaning must cover both memory and file paths')
    # Update only control timing for the SSD1683 paths (39 is an alias)
    # and UC8253. Preserve every frozen wire and result field.
    revision = json.loads((BASELINE.parent/'compatibility-panel-control-timing.json').read_text(encoding='utf-8'))
    timing_fields = {'control_hash', 'rtos_ms', 'rom_us'}
    allowed_panels = {38, 39, 40, 41, 45}
    changed_panels = set()
    for item in revision['changes']:
        panel = item['panel']
        before, after = item['before'], item['after']
        if (panel not in allowed_panels or panel in changed_panels or
                before.keys() != timing_fields or after.keys() != timing_fields):
            raise ValueError('Unexpected panel control timing revision')
        for op in range(3):
            key = panel, 0, op
            record = by_key[key]
            if any(record[field] != before[field] for field in timing_fields):
                raise ValueError('Panel control timing frozen preimage changed')
            by_key[key] = {**record, **after}
        changed_panels.add(panel)
    if changed_panels != allowed_panels:
        raise ValueError('Panel control timing revision must cover exactly the intended panels')
    return sorted(by_key.values(),key=trace_key)

def capture():
    with tempfile.TemporaryDirectory(prefix='msp-epd-compat-') as tmp:
        exe = Path(tmp) / 'probe'
        subprocess.run(['cc','-std=gnu11','-O1','-g','-fsanitize=address,undefined',
                        '-fno-omit-frame-pointer','-Wno-unused-parameter',
                        '-Wno-missing-field-initializers','-I'+str(ROOT/'test/epd/include'),
                        '-I'+str(ROOT/'main'),str(ROOT/'test/epd/compatibility_probe.c'),'-o',str(exe)],check=True)
        result=subprocess.run([str(exe)],cwd=tmp,check=True,capture_output=True,text=True)
        return json.loads(result.stdout)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--capture',type=Path,help='Capture to a new file; never overwrites a baseline')
    args=parser.parse_args()
    actual=capture()
    if args.capture:
        args.capture.parent.mkdir(parents=True,exist_ok=True)
        with args.capture.open('x',encoding='utf-8') as out:
            json.dump(actual,out,indent=2);out.write('\n')
        print(f'Captured {len(actual)} traces into {args.capture}')
    else:
        expected=expected_traces()
        if actual!=expected:
            actual_by_key={trace_key(record):record for record in actual}
            expected_by_key={trace_key(record):record for record in expected}
            mismatches=sorted(key for key in actual_by_key.keys()|expected_by_key.keys()
                              if actual_by_key.get(key)!=expected_by_key.get(key))
            raise SystemExit(f'Compatibility mismatch: actual={len(actual)} expected={len(expected)} cases={mismatches}')
        print(f'PASS {len(actual)} frozen traces: bytes, GPIO/delays, geometry, BUSY, profile and capabilities')

if __name__=='__main__':main()
