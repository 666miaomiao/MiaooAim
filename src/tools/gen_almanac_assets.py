#!/usr/bin/env python3
"""Generate isolated Noto 700 MEFs and SVG metrics from one glyph geometry."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import shutil
import statistics
import struct

from PIL import Image, ImageDraw, ImageFont
from fetch_almanac_font import WEEKDAY_CHARS, charset, prepare

REVISION = 'native42-v2'
FILES = ('alm16.mef', 'alm24.mef', 'alm32.mef', 'alm48.mef', 'almanac84.mef',
         'almanac-preview.ttf', 'almanac-metrics.json', 'alm-OFL.txt')


def body_geometry(font, ch, px):
    """Retain the existing horizontal fit and advances exactly."""
    bb = font.getbbox(ch)
    gw, gh = bb[2] - bb[0], bb[3] - bb[1]
    advance = px if ord(ch) >= 128 else min(px, max(1, round(font.getlength(ch)), gw + 2))
    maximum_w, maximum_h = (advance - 2 if ord(ch) < 128 else px - 2), px - 2
    if gw and gh:
        ratio = min(1.0, maximum_w / gw, maximum_h / gh)
        nw, nh = max(1, round(gw * ratio)), max(1, round(gh * ratio))
    else:
        nw, nh = max(1, gw), max(1, gh)
    ox = 1 if ord(ch) < 128 else (px - nw) // 2
    return bb, advance, nw, nh, ox, (px - nh) // 2


def common_alignment(font, characters, px):
    """Pick a CJK-sized vertical scale and one baseline, without ASCII outliers."""
    ascent = font.getmetrics()[0]
    rows = []
    for ch in characters:
        if ord(ch) < 0x2e80:
            continue
        bb, _, _, nh, _, old_oy = body_geometry(font, ch, px)
        gw, gh = bb[2] - bb[0], bb[3] - bb[1]
        if not gw or not gh:
            continue
        glyph = Image.new('L', (gw, gh), 0)
        ImageDraw.Draw(glyph).text((-bb[0], -bb[1]), ch, font=font, fill=255)
        ink = glyph.getbbox()
        if ink:
            rows.append((ch, ascent - bb[1] - ink[1], bb[1] + ink[3] - ascent,
                         nh / gh, old_oy + (nh / gh) * (ascent - bb[1])))
    if not rows:
        raise ValueError('Common line alignment requires non-empty CJK glyphs')
    scale = statistics.median(row[3] for row in rows)
    anchors = [row for row in rows if row[0] in '星期'] if px == 48 else rows
    preferred = round(statistics.median(row[4] for row in (anchors or rows)))
    above = max(0, max(row[1] for row in rows))
    below = max(0, max(row[2] for row in rows))
    candidates = []
    for baseline in range(1, px):
        fit = min(scale, baseline / above if above else scale,
                  (px - baseline) / below if below else scale)
        candidates.append((fit, -abs(baseline - preferred), baseline))
    scale, _, baseline = max(candidates)
    return scale, baseline


def baseline_canvas(glyph, px, ox, sx, baseline, sy, source_baseline):
    """LANCZOS samples the same fractional affine transform encoded for SVG.

    Padding permits a float resize box outside the glyph crop. No rounded
    crop-top paste is allowed to move the line baseline by a pixel.
    """
    left, top = -ox / sx, source_baseline - baseline / sy
    right, bottom = left + px / sx, top + px / sy
    pl, pt = max(0, math.ceil(-left)), max(0, math.ceil(-top))
    pr, pb = max(0, math.ceil(right - glyph.width)), max(0, math.ceil(bottom - glyph.height))
    padded = Image.new('L', (glyph.width + pl + pr, glyph.height + pt + pb), 0)
    padded.paste(glyph, (pl, pt))
    return padded.resize((px, px), Image.Resampling.LANCZOS,
                         box=(left + pl, top + pt, right + pl, bottom + pt))


def pack_with_metric(font, ch, px, em, alignment=None):
    """One measured transform drives both 1bpp glyph and the SVG 8-tuple."""
    bb = font.getbbox(ch)
    gw, gh = bb[2] - bb[0], bb[3] - bb[1]
    glyph = None
    if gw and gh:
        glyph = Image.new('L', (gw, gh), 0)
        ImageDraw.Draw(glyph).text((-bb[0], -bb[1]), ch, font=font, fill=255)
    if px == 84:
        crop = glyph.getbbox() if glyph is not None else None
        if crop is None:
            raise ValueError('Digit has no outline')
        glyph = glyph.crop(crop)
        bb = (bb[0] + crop[0], bb[1] + crop[1], bb[0] + crop[2], bb[1] + crop[3])
        gw, gh = glyph.size
        advance, nw, nh, ox, oy = 78, 74, 82, 2, 1
        if gw < nw or gh < nh:
            raise ValueError('Digit source must be large enough for downsampling')
    else:
        if alignment is None:
            raise ValueError('Native body glyphs require a common line alignment')
        bb, advance, nw, nh, ox, _ = body_geometry(font, ch, px)
        sx = nw / gw if gw else 1.0
        sy, baseline = alignment
        if glyph is not None:
            ink = glyph.getbbox()
            if ink:
                above = font.getmetrics()[0] - bb[1] - ink[1]
                below = bb[1] + ink[3] - font.getmetrics()[0]
                # Rare ASCII ascenders/descenders fit individually; they never
                # make all Chinese labels smaller, and share the same baseline.
                sy = min(sy, baseline / above if above > 0 else sy,
                         (px - baseline) / below if below > 0 else sy)
            canvas = baseline_canvas(glyph, px, ox, sx, baseline, sy,
                                     font.getmetrics()[0] - bb[1])
        else:
            canvas = Image.new('L', (px, px), 0)
        metric = [advance, em, ox, baseline, sx, sy, -bb[0], 0]
        stride = (px + 7) // 8
        bits = bytearray(stride * px)
        pixels = canvas.load()
        for y in range(px):
            for x in range(advance):
                if pixels[x, y] >= 128:
                    bits[y * stride + x // 8] |= 0x80 >> (x % 8)
        return advance, bytes(bits), metric
    sx, sy = (nw / gw if gw else 1.0), (nh / gh if gh else 1.0)
    metric = [advance, em, ox, oy, sx, sy, -bb[0], font.getmetrics()[0] - bb[1]]
    canvas = Image.new('L', (px, px), 0)
    if gw and gh:
        if glyph.size != (nw, nh):
            glyph = glyph.resize((nw, nh), Image.Resampling.LANCZOS)
        canvas.paste(glyph, (ox, oy))
    stride = (px + 7) // 8
    bits = bytearray(stride * px)
    pixels = canvas.load()
    for y in range(px):
        for x in range(advance):
            if pixels[x, y] >= 128:
                bits[y * stride + x // 8] |= 0x80 >> (x % 8)
    return advance, bytes(bits), metric


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    source, source_record = prepare(root, root / 'tools/fonts/almanac')
    chars = charset(root)
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, out / 'almanac-preview.ttf')
    shutil.copyfile(root / 'tools/fonts/almanac/OFL.txt', out / 'alm-OFL.txt')
    font_source = {key: source_record[key] for key in (
        'repo', 'commit', 'source_url', 'source_sha256', 'source_bytes', 'license_id',
        'license_url', 'license_sha256', 'weight', 'family', 'static_sha256')}
    font_source['subset_sha256'] = hashlib.sha256((out / 'almanac-preview.ttf').read_bytes()).hexdigest()
    metrics = {}
    for px in (16, 24, 32, 48, 84):
        selected = '0123456789' if px == 84 else WEEKDAY_CHARS if px == 48 else chars
        selected = ''.join(sorted(set(selected), key=ord))
        # 224 also gives the narrow '1' at least 74 source ink pixels; every
        # digit is downsampled, so the browser never needs an upscaling metric.
        em = 224 if px == 84 else px
        font = ImageFont.truetype(str(source), em)
        alignment = None if px == 84 else common_alignment(font, selected, px)
        glyph_bytes = ((px + 7) // 8) * px
        records = bytearray(b'MEF2' + struct.pack('<HHI', px, glyph_bytes, len(selected)))
        metrics[str(px)] = {}
        for ch in selected:
            advance, bits, metric = pack_with_metric(font, ch, px, em, alignment)
            if not 1 <= advance <= (78 if px == 84 else px):
                raise ValueError('Glyph advance exceeds its native cell')
            records.extend(struct.pack('<IB', ord(ch), advance) + bits)
            metrics[str(px)][str(ord(ch))] = metric
        name = 'almanac84.mef' if px == 84 else f'alm{px}.mef'
        (out / name).write_bytes(records)
    (out / 'almanac-metrics.json').write_text(json.dumps({
        'revision': REVISION, 'font_source': font_source, 'glyphs': metrics,
    }, separators=(',', ':')) + '\n', encoding='utf-8')
    manifest = {name: {'bytes': (out / name).stat().st_size,
                      'sha256': hashlib.sha256((out / name).read_bytes()).hexdigest()} for name in FILES}
    manifest['font_source'] = font_source
    (out / 'almanac-manifest.json').write_text(json.dumps(manifest, sort_keys=True, indent=2) + '\n', encoding='utf-8')
    for obsolete in ('almanac-preview-metrics.json', 'almanac-preview-manifest.json'):
        (out / obsolete).unlink(missing_ok=True)
    print(json.dumps({'revision': REVISION, 'glyphs': {size: len(table) for size, table in metrics.items()},
                      'bytes': {name: manifest[name]['bytes'] for name in FILES}, 'font_source': font_source}))


if __name__ == '__main__':
    main()
