"""Read the EPD single translation unit, including its private implementation files."""
from pathlib import Path
import re

ROOT=Path(__file__).resolve().parents[1]
ENTRY=ROOT/'main/epd_stub.c'
INCLUDE=re.compile(r'^\s*#\s*include\s+"([^"]+)"\s*$',re.M)

def _child(parent,name):
    target=(parent.parent/name).resolve()
    private=(ROOT/'main/epd').resolve()
    return target if target.is_file() and target.is_relative_to(private) else None

def source_files(entry=ENTRY):
    seen=set();result=[]
    def visit(path):
        path=Path(path).resolve()
        if path in seen:return
        seen.add(path);result.append(path)
        for match in INCLUDE.finditer(path.read_text(encoding='utf-8')):
            child=_child(path,match[1])
            if child:visit(child)
    visit(entry)
    return result

def read_source(entry=ENTRY):
    seen=set()
    def expand(path):
        path=Path(path).resolve()
        if path in seen:return ''
        seen.add(path);text=path.read_text(encoding='utf-8')
        def include(match):
            child=_child(path,match[1])
            return expand(child) if child else match[0]
        return INCLUDE.sub(include,text)
    return expand(entry)
