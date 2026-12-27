"""Create inert, hashed inputs for REA; do not run the extracted application."""
from hashlib import sha256
from html.parser import HTMLParser
import json
from pathlib import Path


class Scripts(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=False)
        self.active = None
        self.scripts = []

    def handle_starttag(self, tag, attrs):
        if tag.lower() == "script":
            attrs = dict(attrs)
            if not attrs.get("src") and attrs.get("type", "").lower() in (
                "", "text/javascript", "application/javascript", "module"
            ):
                self.active = {"line": self.getpos()[0], "parts": []}

    def handle_data(self, data):
        if self.active is not None:
            self.active["parts"].append(data)

    def handle_endtag(self, tag):
        if tag.lower() == "script" and self.active is not None:
            self.scripts.append(self.active)
            self.active = None


root = Path(__file__).resolve().parents[1]
out = root / "output" / "rea-ac073" / "extracted"
out.mkdir(parents=True, exist_ok=True)
html = (root / "web/index.html").read_bytes()
parser = Scripts()
parser.feed(html.decode("utf-8-sig"))
assert len(parser.scripts) == 2, "Review extraction if the page script structure changes"
manifest = {"mode": "static-only", "inputs": []}
for i, script in enumerate(parser.scripts, 1):
    name = f"index-inline-{i}.js"
    text = f"// Inert copy of web/index.html script at line {script['line']}.\n" + "".join(script["parts"])
    data = text.encode("utf-8")
    (out / name).write_bytes(data)
    manifest["inputs"].append({
        "file": name, "source": "web/index.html", "source_sha256": sha256(html).hexdigest(),
        "source_script_tag_line": script["line"], "added_prefix_lines": 1,
        "sha256": sha256(data).hexdigest(),
    })
for name in ("image_processor.js", "opendisplay_dither.js"):
    data = (root / "web" / name).read_bytes()
    (out / name).write_bytes(data)
    manifest["inputs"].append({
        "file": name, "source": "web/" + name,
        "source_sha256": sha256(data).hexdigest(), "sha256": sha256(data).hexdigest(),
    })
(out / "source-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
print(json.dumps({"directory": str(out), "script_count": len(parser.scripts), "executed": False}))
