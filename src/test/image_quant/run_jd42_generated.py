"""Host-verify generated PNG bytes with both production PNG decoder choices.

Run tools/jd42_photo_compare.mjs first (with the project Node/sharp installation).
This script compiles host programs in a temporary directory, never ESP-IDF.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--fixtures", type=Path, default=ROOT / "output/jd42-photo-v2-20261030")
args = parser.parse_args()
report_path = args.fixtures / "quality-report.json"
if not report_path.exists():
    raise SystemExit("Generate fixtures with: node tools/jd42_photo_compare.mjs")
report = json.loads(report_path.read_text(encoding="utf-8"))
for name, filename in (("processor", "web/image_processor.js"), ("generator", "tools/jd42_photo_compare.mjs"), ("photo", "../docs/images/device-42-cat.jpg")):
    assert hashlib.sha256((ROOT / filename).read_bytes()).hexdigest() == report["source_sha256"][name], "Stale generated fixtures"
assert [item['name'] for item in report['images']] == ['tone-chart', 'fine-detail', 'cat']
fixtures = [args.fixtures / (item["name"] + "-new.png") for item in report["images"]]
for fixture, item in zip(fixtures, report["images"]):
    assert hashlib.sha256(fixture.read_bytes()).hexdigest() == item["new_sha256"], "Fixture bytes changed"
with tempfile.TemporaryDirectory(prefix="msp-jd42-generated-") as temporary:
    project = Path(temporary)
    (project / "CMakeLists.txt").write_text(f'''cmake_minimum_required(VERSION 3.16)
project(jd42_generated_host C)
add_subdirectory("{(ROOT / 'test/image_quant').as_posix()}" original)
add_executable(jd42_generated
    "{(ROOT / 'test/image_quant/test_jd42_generated.c').as_posix()}"
    "{(ROOT / 'main/lodepng.c').as_posix()}"
    "{(ROOT / 'main/image_png_decode.c').as_posix()}")
foreach(property INCLUDE_DIRECTORIES COMPILE_FEATURES COMPILE_DEFINITIONS COMPILE_OPTIONS LINK_OPTIONS)
    get_target_property(value image_quant_tests ${{property}})
    if(value)
        set_property(TARGET jd42_generated PROPERTY ${{property}} "${{value}}")
    endif()
endforeach()
get_target_property(libraries image_quant_tests LINK_LIBRARIES)
if(libraries)
    target_link_libraries(jd42_generated PRIVATE ${{libraries}})
endif()
''', encoding="utf-8")
    for official in ("OFF", "ON"):
        build = project / official
        subprocess.run(["cmake", "-S", str(project), "-B", str(build), "-G", "Ninja",
                        "-DIMAGE_QUANT_SANITIZE=ON", "-DIMAGE_QUANT_OFFICIAL=" + official], check=True)
        subprocess.run(["cmake", "--build", str(build), "--target", "jd42_generated", "--parallel", "2"], check=True)
        subprocess.run([str(build / "jd42_generated"), *(str(fixture) for fixture in fixtures)], check=True)
        print("PASS generated ID37 framebuffer; IMAGE_QUANT_OFFICIAL=" + official)
