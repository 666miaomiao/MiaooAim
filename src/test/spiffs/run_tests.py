"""Test the firmware's user filesystem startup policy without a device."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="msp-spiffs-") as tmp:
    exe = Path(tmp) / "first-mount"
    includes = ["test/spiffs", "test/epd/include", "test/almanac/include"]
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie",
                    *["-I" + str(root / path) for path in includes],
                    str(root / "test/spiffs/test_first_mount.c"), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
