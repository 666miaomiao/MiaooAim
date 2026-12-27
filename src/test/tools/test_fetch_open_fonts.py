"""Offline regression checks for font cache paths."""
import io
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[2] / "tools"
sys.path.insert(0, str(TOOLS))
import fetch_open_fonts as fonts
sys.path.pop(0)


class FontCachePaths(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.addCleanup(os.chdir, Path.cwd())
        os.chdir(tmp.name)

    def test_failure_reports_actual_cache(self):
        for args, expected in [
            ([], TOOLS / "fonts" / "noto"),
            (["--out-dir", "test cache"], Path.cwd() / "test cache"),
        ]:
            with self.subTest(args=args), patch.object(sys, "argv", ["fetch", *args]), \
                    patch.object(sys, "stderr", new_callable=io.StringIO) as err, \
                    patch.object(fonts, "copy_local_fallback", return_value=False), \
                    patch.object(fonts, "fetch", side_effect=OSError("offline")) as fetch:
                self.assertEqual(fonts.main(), 1)
                self.assertEqual(fetch.call_args.args[1].parent, expected)
                self.assertIn(str(expected), err.getvalue())

    def test_same_source_and_destination(self):
        cached = Path("sample.ttf")
        cached.write_bytes(b"test")
        self.assertTrue(fonts.copy_local_fallback(cached.name, cached.absolute(), 4, [Path(".")]))
        self.assertEqual(cached.read_bytes(), b"test")


if __name__ == "__main__":
    unittest.main()
