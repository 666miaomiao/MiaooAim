"""Extract a C function from the actual driver sources for host-only tests."""
import re
from epd_sources import source_files

# Ignore braces in comments, strings, and character literals while finding the
# closing function brace. Preserve the source slice verbatim in the fixture.
TOKENS = re.compile(r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]')


def extract(path, name):
    pattern=rf"^(?:static[ \t]+)?(?:esp_err_t|display_action_result_t|fb_t|unsigned|bool|void|int|uint8_t|uint32_t|weather_provider_t|weather_code_info_t|power_wake_plan_t|const char|char)[ \t]+\*?{re.escape(name)}\s*\([^;{{}}]*\)\s*\{{"
    matches=[]
    for candidate in source_files(path):
        text=candidate.read_text(encoding='utf-8')
        matches.extend((candidate,text,match) for match in re.finditer(pattern,text,re.MULTILINE))
    if len(matches) != 1:
        raise ValueError(f"Expected one definition of {name} in {path}")
    path,source,match = matches[0]
    start = match.start()
    depth = 1
    for token in TOKENS.finditer(source, match.end()):
        if token.group() == "{":
            depth += 1
        elif token.group() == "}":
            depth -= 1
            if depth == 0:
                line = source.count("\n", 0, start) + 1
                return f'#line {line} "{path.as_posix()}"\n' + source[start:token.end()] + "\n"
    raise ValueError(f"Unclosed function {name}")
