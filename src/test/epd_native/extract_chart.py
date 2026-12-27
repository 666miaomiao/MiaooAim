"""Compile the actual pattern and packing functions without the hardware layer."""
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "tools"))
import epd_test_extract as module

source = root / "main/epd_stub.c"
Path(sys.argv[1]).write_text("\n".join(module.extract(source, name) for name in
    ["plane_bit_set", "plane_byte_or_fill", "uc8159_interleave_color", "ac073tc1_pixel",
     "draw_ed057tc1_test_pattern", "draw_e6_test_pattern"]), encoding="utf-8")
