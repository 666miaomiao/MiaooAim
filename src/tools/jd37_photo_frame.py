#!/usr/bin/env python3
"""Prepare an ID37 L04 portrait or landscape picture for the USB lab's IMAGE command."""

import argparse
import json
import math
from pathlib import Path

from PIL import Image, ImageChops, ImageFilter, ImageOps


# Approximate relative JPEG luma, scaled between the measured white and factory black.
# Slots 0..3 use stock white followed by hold/1/2/4 pulses; slot 4 holds stock black.
PAPER_LUMA = (255, 169, 96, 19, 0)
# Schematic ink examples. The four colored pulse responses are under test.
PREVIEW_RGB = tuple((tone, tone, tone) for tone in PAPER_LUMA) + (
    (183, 43, 48), (156, 36, 42), (123, 29, 36), (85, 25, 32),
    (229, 187, 50), (194, 156, 39), (153, 121, 35), (106, 84, 34),
)


def measured_palette(report):
    rows = [report["gray_whitest_first"], report["red_pulses_0_1_2_4"],
            report["yellow_pulses_0_1_2_4"]]
    if [len(row) for row in rows] != [5, 4, 4]:
        raise ValueError("Expected 5 gray, 4 red and 4 yellow patches")
    for row in (rows[0], rows[2]):
        if any(a["Y"] <= b["Y"] for a, b in zip(row, row[1:])):
            raise ValueError("Gray and yellow calibration brightness must decrease in code order")
    rgb = tuple(tuple(p["rgb"]) for row in rows for p in row)
    if any(len(v) != 3 or any(not 0 <= c <= 255 for c in v) for v in rgb):
        raise ValueError("Invalid measured RGB triplet")
    def normalize(row):
        black = row[-1]["Y"]
        span = row[0]["Y"] - black
        return [255 * (p["Y"] - black) / span for p in row]
    return rgb, normalize(rows[0]), normalize(rows[2])


def to_indices(rgb, levels, stock_colors, gray_luma, yellow_luma):
    luma = rgb.convert("L", (0.2126, 0.7152, 0.0722, 0))
    nearest = [min(range(levels), key=lambda index: abs(value - gray_luma[index]))
               for value in range(256)]
    logical = luma.point(nearest)
    if stock_colors:
        # Keep skin, shadows and low-saturation highlights on the gray ladder.
        # Use the two factory inks for saturated warm regions of the photo.
        hsv = rgb.convert("HSV").tobytes()
        source_luma = luma.tobytes()
        codes = bytearray(logical.tobytes())
        if yellow_luma:
            # Map the input yellow luminance range to the measured yellow row.
            # A full sRGB yellow has luma 236.6 using the coefficients above.
            yellow_codes = [9 + min(range(4), key=lambda j: abs(y * 255 / 236.6 - yellow_luma[j]))
                            for y in range(256)]
        for i, (h, s, v) in enumerate(zip(hsv[::3], hsv[1::3], hsv[2::3])):
            if s >= 135 and v >= 48:
                if h <= 23 or h >= 237:
                    codes[i] = 5
                elif h <= 49:
                    codes[i] = yellow_codes[source_luma[i]] if yellow_luma else 9
        logical = Image.frombytes("L", logical.size, bytes(codes))
    return logical


def add_swatches(photo):
    page = Image.new("L", (300, 400), 0)
    page.paste(photo, (0, 0))
    for top, bottom, codes in ((304, 332, range(5)), (336, 366, range(5, 9)),
                               (370, 400, range(9, 13))):
        width = page.width // len(codes)
        for i, code in enumerate(codes):
            page.paste(code, (i * width, top, (i + 1) * width, bottom))
    return page


def tone8_palette(report):
    if "tone8_relative_rgb" in report:
        colors = report["tone8_relative_rgb"]
        if not isinstance(colors, list) or len(colors) != 32:
            raise ValueError("Expected 32 measured RGB colors")
        for color in colors:
            if not isinstance(color, (list, tuple)) or len(color) != 3 or not all(
                type(c) in (int, float) and math.isfinite(c) for c in color
            ):
                raise ValueError("Each measured color must have three finite RGB values")
        return [tuple(c) for c in colors]
    families = ("white", "black", "red", "yellow")
    samples = []
    for photo in report["photos"].values():
        rows = photo["rows"]
        black = rows["black"]["Y_divided_by_local_white"][0]
        white = rows["white"]["Y_divided_by_local_white"][0]
        if white <= black:
            raise ValueError("Expected a positive white-to-black interval")
        colors = []
        for family in families:
            row = rows[family]
            if len(row["cells"]) != 8 or len(row["local_white_strip_Y"]) != 8:
                raise ValueError(f"Expected eight {family} patches and local white samples")
            for cell, local_white in zip(row["cells"], row["local_white_strip_Y"]):
                if local_white <= 0:
                    raise ValueError("Local white must have positive luminance")
                colors.append(tuple((channel / local_white - black) / (white - black)
                                    for channel in cell["rgb"]))
        samples.append(colors)
    if not samples:
        raise ValueError("Expected at least one photographed chart")
    return [tuple(sum(channel) / len(samples) for channel in zip(*colors)) for colors in zip(*samples)]


def tone8_preview_channel(relative):
    # Black and white in the simulated paper preview occupy a smaller range than the monitor.
    return max(0, min(255, round(32 + 200 * relative)))


def tone8_ochre_pairs(neutrals, yellows):
    """Model color between nearby native tones, including gray mixed with ochre."""
    neighbors = list(zip(neutrals, neutrals[1:])) + list(zip(yellows, yellows[1:]))
    # Large cross-ink jumps produce bright yellow pinpoints in muted highlights.
    neighbors.extend((n, y) for n in neutrals for y in yellows
                     if abs(n[1] - y[1]) < 39 and abs(n[3] - y[3]) < 49)
    pairs = []
    for first, second in neighbors:
        i, light, a, b = first
        j, light2, a2, b2 = second
        dl, da, db = light2 - light, a2 - a, b2 - b
        length = dl*dl + da*da + db*db
        if length:
            # Discourage visible light/dark peppering when two close inks can do the job.
            grain = 0.18*dl*dl + 0.08*(da*da + db*db)
            pairs.append((i, j, light, a, b, dl, da, db, length, grain))
    if not pairs:
        raise ValueError("The neutral and ochre calibration must contain distinct tones")
    return pairs


def tone8_ochre_index(pairs, light, a, b, threshold, relief):
    best_score = float("inf")
    for i, j, il, ia, ib, dl, da, db, length, grain in pairs:
        el, ea, eb = light - il, a - ia, b - ib
        projection = el*dl + ea*da + eb*db
        share = min(1.0, max(0.0, (projection - grain/2) / (length - grain)))
        score = (el-share*dl)**2 + (ea-share*da)**2 + (eb-share*db)**2 + grain*share*(1-share)
        if score < best_score:
            best_score = score
            first, second, fraction, light_step = i, j, share, dl
    if first <= 8 < second:
        # Let real light ridges in the source take the lighter of the two inks.
        threshold = 0.5 + 0.78*(threshold - 0.5) + (relief if light_step < 0 else -relief)
    return second if threshold < fraction else first


def tone8_neutral_index(neutrals, light, threshold):
    for lower, upper in zip(neutrals, neutrals[1:]):
        if light <= upper[1]:
            if light <= lower[1]:
                return lower[0]
            share = (light - lower[1]) / (upper[1] - lower[1])
            # Favor the native gray near each endpoint. Midtones still change continuously.
            dark, bright = (1 - share)**2.2, share**2.2
            return upper[0] if threshold < bright / (bright + dark) else lower[0]
    return neutrals[-1][0]


def tone8_lightness(value):
    return value * 0.55 + 3.5 * (1 - ((value - 127.5) / 127.5)**2)


def paper_coordinates(rgb):
    red, green, blue = rgb
    return (0.299*red + 0.587*green + 0.114*blue, 0.7*(red - green),
            0.7*((red + green)*0.5 - blue))


def continuous_ramp_weight(luma, x, y, width, height):
    """Detect a sustained lightness gradient in any direction across a 41px patch."""
    left = min(max(x - 20, 0), width - 41)
    top = min(max(y - 20, 0), height - 41)
    tl, tr = luma[left, top], luma[left + 40, top]
    bl, br = luma[left, top + 40], luma[left + 40, top + 40]
    dx = (tr + br - tl - bl) / 2
    dy = (bl + br - tl - tr) / 2
    strength = min(1.0, max(0.0, max(abs(dx), abs(dy)) - 1))
    if strength == 0:
        return 0.0
    level = (tl + tr + bl + br) / 4 - (dx + dy) / 2
    deviation = 0.0
    for row in range(5):
        for col in range(5):
            expected = level + (col*dx + row*dy)/4
            deviation = max(deviation, abs(luma[left + 10*col, top + 10*row] - expected))
            if deviation >= 2:
                return 0.0
    return strength * min(1.0, 2 - deviation)


def calibrated_photo_indices(image, palette, quiet_background=False):
    """Correct the neighborhood color of the native-tone rendering using the measured inks."""
    base = tone8_photo_indices(image, palette)
    proof = Image.frombytes("P", image.size, base.tobytes())
    proof.putpalette([channel for rgb in palette for channel in rgb])
    paper = image.point([tone8_preview_channel(i / 255) for i in range(256)] * 3)
    blur = ImageFilter.GaussianBlur(1.35)
    predicted = proof.convert("RGB").filter(blur).load()
    target = paper.filter(blur).load()
    source = paper.load()
    base_pixels = base.load()
    if quiet_background:
        smooth_luma = paper.convert("L").filter(ImageFilter.GaussianBlur(1))
        local_range = ImageChops.subtract(smooth_luma.filter(ImageFilter.MaxFilter(5)),
                                          smooth_luma.filter(ImageFilter.MinFilter(5))).load()
        ramp_luma = image.convert("L").filter(ImageFilter.GaussianBlur(1)).load()

    # Pick how much of a nearby ink would correct the local bias. Penalize large
    # dot-to-dot contrast so minor profile errors do not add visibly saturated dots.
    inks = [paper_coordinates(color) for color in palette]
    alternatives = []
    for light, a, b in inks:
        options = []
        for j, (jl, ja, jb) in enumerate(inks):
            dl, da, db = jl - light, ja - a, jb - b
            length = dl*dl + da*da + db*db
            if length == 0 or abs(dl) > 78:
                continue
            variance = 0.095*dl*dl + 0.115*(da*da + db*db)
            options.append((j, dl, da, db, 1 / (length - variance), variance, length))
        alternatives.append(options)

    fine, hue = tone8_rank_tiles()
    grays = sorted((light, i) for i, (light, _, _) in enumerate(inks[:9]))
    width, height = image.size
    result = bytearray(base.tobytes())
    for y in range(height):
        for x in range(width):
            i = base_pixels[x, y]
            il, ia, ib = inks[i]
            local_rgb = target[x, y]
            yl, ya, yb = paper_coordinates(local_rgb)
            vl, va, vb = paper_coordinates(predicted[x, y])
            pl, pa, pb = paper_coordinates(source[x, y])
            # On the photographed sheet, closely spaced fine dots in pale, flat areas
            # added grain and excess light. Give the two neighboring neutral tones a
            # smooth, darker coverage curve; keep contours and colorful pixels intact.
            flat = max(0.0, 1 - abs(pl-yl)/8)
            flat *= min(1.0, max(0.0, (22 - max(local_rgb) + min(local_rgb))/10))
            flat *= min(1.0, max(0.0, (yl - 143)/18))
            zone_rank = fine[((y+19) & 63)*64 + ((x+31) & 63)]
            quiet_weight = 0.0
            if quiet_background:
                # Require a pale, low-chroma neighborhood. The local lightness range
                # protects lettering, eyes and sharp texture even on a pale pixel.
                quiet_weight = min(1.0, max(0.0, (yl - 151)/12))
                quiet_weight *= min(1.0, max(0.0, (25 - max(local_rgb) + min(local_rgb))/8))
                quiet_weight *= min(1.0, max(0.0, (19 - local_range[x, y])/9))
            selection = (zone_rank+0.5)/256
            if quiet_weight > selection and min(width, height) >= 41:
                # A small local range also occurs inside a long, intentional gradient.
                # Restore its calibrated transition progressively as a plane fits it.
                quiet_weight *= 1 - continuous_ramp_weight(ramp_luma, x, y, width, height)
            if max(flat, quiet_weight) > selection:
                rank = (fine[(y & 63)*64 + (x & 63)] + 0.5)/256
                gray = grays[-1][1]
                for (low, lower), (high, upper) in zip(grays, grays[1:]):
                    if pl <= high:
                        share = max(0.0, (pl-low)/max(0.001, high-low))
                        coverage = share**2.2
                        if quiet_weight > selection:
                            # Favor solid gray at low coverage, then ease into the
                            # brighter shade. The linear term keeps both ends of
                            # the ramp moving and avoids a hard contour.
                            transition = max(0.0, (share - 0.44) / 0.56)
                            eased = transition**2 * (3 - 2*transition)
                            coverage = 0.15*share + 0.85*eased
                        gray = upper if rank < coverage else lower
                        break
                result[y*width + x] = gray
                continue
            el = 0.80*(yl-vl) + 0.20*(pl-il)
            ea = 0.80*(ya-va) + 0.20*(pa-ia)
            eb = 0.80*(yb-vb) + 0.20*(pb-ib)
            neutral = max(ya, yb) < 12
            ochre = yb > 1.6*abs(ya) and yb > 12 and local_rgb[0] >= local_rgb[1]
            peach = not ochre and yl > 85 and ya > 5 and yb > 0 and ya+yb < 86
            if peach:
                # The physical proof retained a small red cast and lost yellow in
                # light skin. Bias the warm midtones only, leaving oranges alone.
                ea -= 5.0
                eb += 5.0
            if ochre:
                # Strengthen existing brown pixels before adding pigment to gray highlights.
                amount = 0.54 if i <= 8 else 1.45
                ea *= amount
                eb = (eb + 2.5) * amount
                el -= 2.0
            best_gain = 0
            replacement = i
            for j, dl, da, db, scale, variance, length in alternatives[i]:
                # A small amount of a similarly bright warm ink offsets the cool cast
                # of the native middle grays. Limit coverage to keep flat paper clean.
                warm_gray = neutral and j > 8
                if warm_gray and (j >= 16 or abs(dl) > 38 or max(palette[j]) - min(palette[j]) > 95):
                    continue
                if ochre and (16 <= j < 24 or (i <= 8 and j in (24, 25, 26))):
                    continue
                warm_highlight = ochre and i <= 8 and 8 < j < 16
                peach_ochre = peach and 11 <= i < 16 and 26 <= j < 32 and abs(dl) < 43
                if peach and (abs(dl) > 52 or (j >= 16 and not peach_ochre)):
                    continue
                projection = el*dl + ea*da + eb*db
                max_coverage = 1.0
                if warm_gray or peach_ochre:
                    max_coverage = 0.085
                elif warm_highlight:
                    max_coverage = 0.14
                coverage = min(max_coverage, max(0.0, (projection - variance/2)*scale))
                gain = coverage*(2*projection - coverage*length - variance*(1-coverage))
                if gain > best_gain:
                    best_gain, replacement, share = gain, j, coverage
                    chroma_step = da*da + db*db
            if replacement == i:
                continue
            if chroma_step > 32**2:
                cut = (hue[(y & 127)*128 + (x & 127)] + 0.5) / 256
                relief = max(-0.20, min(0.20, (pl - yl)*0.023))
                cut += relief if inks[replacement][0] < il else -relief
            else:
                cut = (fine[(y & 63)*64 + (x & 63)] + 0.5) / 256
            if cut < share:
                result[y*width + x] = replacement
    return Image.frombytes("L", image.size, bytes(result))


def tone8_rank_tiles():
    # fineMonoMask(0.82) from the editor. Color decisions use a smoother spatial
    # threshold while neutral shades use the fine mask at native resolution.
    with Image.open(Path(__file__).parent / "assets" / "jd37-fine-rank.png") as tile:
        hue = ImageOps.equalize(tile.resize((128, 128), Image.Resampling.BICUBIC))
        return tile.tobytes(), hue.tobytes()


def tone8_photo_indices(image, palette):
    """Match photo pixels to measured inks and distribute small quantization errors."""
    swatches = Image.new("RGB", (len(palette), 1))
    swatches.putdata(palette)
    measured = swatches.convert("LAB")
    # Pillow encodes L* in 0..255. Scale it to 0..140 to give lightness more weight.
    # Code 25 is visually close to factory yellow. Both remain on the reference strip.
    inks = [(i, light * 0.55, a - 128, b - 128)
            for i, (light, a, b) in enumerate(measured.getdata()) if i != 25]
    neutrals = inks[:9]  # the white ladder and factory black
    gray_ramp = sorted(neutrals, key=lambda ink: ink[1])
    ochre_pairs = tone8_ochre_pairs(gray_ramp, [ink for ink in inks if ink[0] >= 24])
    ranks, hue_ranks = tone8_rank_tiles()
    detail = image.filter(ImageFilter.UnsharpMask(radius=1.1, percent=70, threshold=4))
    source = detail.load()
    local_color = image.filter(ImageFilter.GaussianBlur(radius=1.0))
    local_rgb = local_color.load()
    paper_range = [tone8_preview_channel(i / 255) for i in range(256)]
    lab = detail.point(paper_range * 3).convert("LAB").load()
    local_lab = local_color.point(paper_range * 3).convert("LAB").load()
    width, height = detail.size
    indices = bytearray(width * height)
    # Serpentine diffusion avoids a repeating screen pattern. Bound the error to prevent
    # unavailable ink colors from leaving conspicuous speckles in neighboring pixels.
    below = [(0.0, 0.0, 0.0)] * (width + 2)
    for y in range(height):
        step = -1 if y % 2 else 1
        columns = range(width - 1, -1, -1) if step < 0 else range(width)
        current, below = below, [(0.0, 0.0, 0.0)] * (width + 2)
        for x in columns:
            r, _, b = source[x, y]
            light, a, yellow = lab[x, y]
            warmth = min(1.0, max(0.0, (r - b) / 32))
            # Gradually desaturate cool colors outside the four-ink gamut. Keep the subtle
            # red and yellow components of skin rather than thresholding on saturation.
            light = tone8_lightness(light)
            red, green, blue = local_rgb[x, y]
            span = max(red, green, blue) - min(red, green, blue)
            # Use neighborhood hue to avoid switching ink families at every hair strand.
            # A warm yellow-brown has more green than a pink with the same red/blue range.
            gold_fraction = (green - blue) / max(1, red - blue) if red >= green >= blue else 0
            ochre_weight = min(1.0, max(0.0, (gold_fraction - 0.48) / 0.14))
            ochre_weight *= min(1.0, max(0.0, (span - 18) / 15)) * min(1.0, max(0.0, (140 - span) / 35))
            gray_weight = min(1.0, max(0.0, (38 - span) / 16))
            gray_weight *= min(1.0, max(0.0, (light - 60) / 20))
            selection = (ranks[((y + 19) & 63)*64 + ((x + 31) & 63)] + 0.5) / 256
            if selection < max(ochre_weight, gray_weight):
                threshold = (ranks[(y & 63)*64 + (x & 63)] + 0.5) / 256
                if selection < ochre_weight:
                    local_l, ca, cb = local_lab[x, y]
                    local_light = tone8_lightness(local_l)
                    relief = min(0.30, max(-0.30, (light - local_light) * 0.035))
                    light = 0.75*light + 0.25*local_light
                    # Bright desaturated gold exceeds this panel's ochre gamut.
                    light -= 0.23 * max(0.0, light - 58)
                    hue_cut = (hue_ranks[(y & 127)*128 + (x & 127)] + 0.5) / 256
                    index = tone8_ochre_index(ochre_pairs, light, (ca - 128)*0.92,
                                              (cb - 128)*0.92, hue_cut, relief)
                else:
                    index = tone8_neutral_index(gray_ramp, light, threshold)
                indices[y * width + x] = index
                continue
            el, ea, eb = current[x + 1]
            light += el
            # The brightest red ink is still quite dark. Preserve color in bright fabrics
            # while allowing both warm ink and neutral highlights on lower-chroma skin.
            chroma = max(abs(a - 128), abs(yellow - 128))
            gain = warmth * (1 + min(0.21, max(0.0, (chroma - 16) * 0.007)))
            a = (a - 128) * gain + ea
            yellow = (yellow - 128) * gain + eb
            neutral_penalty = min(150.0, 0.45 * (a*a + yellow*yellow))
            best_distance = float("inf")
            for ink in (neutrals if warmth == 0 else inks):
                index, il, ia, ib = ink
                dl, da, db = light - il, a - ia, yellow - ib
                distance = dl*dl + da*da + db*db
                if index <= 8:
                    distance += neutral_penalty
                if distance < best_distance:
                    best_distance, best = distance, ink
            index, il, ia, ib = best
            indices[y * width + x] = index
            dl = max(-4.0, min(4.0, light - il))
            da = max(-1.0, min(1.0, a - ia)) * warmth
            db = max(-1.0, min(1.0, yellow - ib)) * warmth
            for row, offset, weight in ((current, step, 7/16), (below, -step, 3/16),
                                        (below, 0, 5/16), (below, step, 1/16)):
                position = x + 1 + offset
                el, ea, eb = row[position]
                row[position] = (el + weight*dl, ea + weight*da, eb + weight*db)
    return Image.frombytes("L", image.size, bytes(indices))


def prepare_tone8(source, calibration, portrait=False, swatches=False, *, quiet_background=False):
    """Build one raw family*8+level byte per native pixel for the IMAGE8 command."""
    if swatches and not portrait:
        raise ValueError("The four tone8 reference rows use portrait orientation")
    if quiet_background and "tone8_relative_rgb" not in calibration:
        raise ValueError("Quiet background requires a measured tone8 profile")
    source = ImageOps.exif_transpose(source).convert("RGBA")
    white = Image.new("RGBA", source.size, "white")
    white.alpha_composite(source)
    size = (300, 300) if swatches else ((300, 400) if portrait else (400, 300))
    image = ImageOps.fit(white.convert("RGB"), size, Image.Resampling.LANCZOS)
    relative_palette = tone8_palette(calibration)
    palette = [tuple(tone8_preview_channel(c) for c in rgb) for rgb in relative_palette]
    if "tone8_relative_rgb" in calibration:
        logical = calibrated_photo_indices(image, palette, quiet_background)
    else:
        logical = tone8_photo_indices(image, palette)
    if swatches:
        page = Image.new("L", (300, 400), 0)
        page.paste(logical, (0, 0))
        for family in range(4):
            y = 304 + 25*family
            for level in range(8):
                page.paste(8*family + level, (level*300//8, y, (level+1)*300//8, y+21))
        logical = page
    preview = Image.frombytes("P", logical.size, logical.tobytes())
    preview.putpalette([channel for color in palette for channel in color])
    native = logical.transpose(Image.Transpose.ROTATE_90) if portrait else logical
    return native.tobytes(), preview.convert("RGB")


def prepare(source, portrait=False, levels=4, stock_colors=False, swatches=False, calibration=None):
    if levels not in (4, 5):
        raise ValueError("ID37 supports four tested levels and a fifth experimental stock black")
    image = ImageOps.exif_transpose(source).convert("RGBA")
    white = Image.new("RGBA", image.size, "white")
    white.alpha_composite(image)
    if swatches and not (portrait and stock_colors):
        raise ValueError("The reference swatches need portrait orientation and stock colors")
    size = (300, 300) if swatches else ((300, 400) if portrait else (400, 300))
    fitted = ImageOps.fit(white.convert("RGB"), size, Image.Resampling.LANCZOS)
    palette, gray_luma, yellow_luma = (measured_palette(calibration) if calibration is not None
                                      else (PREVIEW_RGB, PAPER_LUMA, None))
    logical = to_indices(fitted, levels, stock_colors, gray_luma, yellow_luma)
    if swatches:
        logical = add_swatches(logical)
    if stock_colors:
        preview = Image.frombytes("P", logical.size, logical.tobytes())
        preview.putpalette([channel for color in palette for channel in color])
        preview = preview.convert("RGB")
    else:
        grays = [int(round(y)) for y in gray_luma]
        preview = logical.point([*grays, *([0] * (256 - len(grays)))])
    native = logical.transpose(Image.Transpose.ROTATE_90) if portrait else logical
    pixels = native.tobytes()
    frame = bytes((hi << 4) | lo for hi, lo in zip(pixels[::2], pixels[1::2]))
    return frame, preview


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path, help="USB image frame (packed IMAGE or unpacked IMAGE8)")
    parser.add_argument("--portrait", action="store_true", help="panel is held with its native top edge on the right")
    parser.add_argument("--levels", type=int, choices=(4, 5), default=4)
    parser.add_argument("--stock-colors", action="store_true", help="retain red and yellow accents")
    parser.add_argument("--swatches", action="store_true", help="put the reference rows below a square color portrait")
    parser.add_argument("--calibration", type=Path, help="measured B-card optics JSON")
    tone8 = parser.add_mutually_exclusive_group()
    tone8.add_argument("--tone8", dest="tone8_calibration", action="store_const",
                       const=Path(__file__).parent / "assets" / "jd37-l04-tone8-palette.json",
                       help="use the photographed ID37 L04 profile and output an IMAGE8 frame")
    tone8.add_argument("--tone8-calibration", type=Path, help="override the IMAGE8 calibration with a measured profile or chart JSON")
    parser.add_argument("--quiet-background", action="store_true", help="trial with fewer dots in pale, low-detail areas of a measured IMAGE8 photo")
    parser.add_argument("--preview", type=Path)
    args = parser.parse_args()
    if args.quiet_background and not args.tone8_calibration:
        parser.error("--quiet-background needs --tone8 or a measured --tone8-calibration profile")
    with Image.open(args.source) as image:
        if args.tone8_calibration:
            if args.calibration:
                parser.error("Select one calibration file")
            calibration = json.loads(args.tone8_calibration.read_text(encoding="utf-8-sig"))
            frame, preview = prepare_tone8(image, calibration, args.portrait, args.swatches,
                                           quiet_background=args.quiet_background)
        else:
            calibration = json.loads(args.calibration.read_text(encoding="utf-8-sig")) if args.calibration else None
            frame, preview = prepare(image, args.portrait, args.levels, args.stock_colors, args.swatches, calibration)
    args.output.write_bytes(frame)
    if args.preview:
        preview.save(args.preview)


if __name__ == "__main__":
    main()
