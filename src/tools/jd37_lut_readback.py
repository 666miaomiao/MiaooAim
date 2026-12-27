#!/usr/bin/env python3
"""Match an ID37 register readback against decoded LUTs from the same panel."""

import argparse
from hashlib import sha256
import json
from pathlib import Path


RECORD_BYTES = 535
CYCLE_BYTES = 536
SETUP_BYTES = 7
READ_BYTES = CYCLE_BYTES * 2 + 2
MTP_BYTES = 4096
MTP_STREAM_BIT = 0x11 * 8 + 22


def decode_mtp_bands(capture):
    """Decode the compressed 4 KiB x4 sample, retaining its original seven prefix bytes."""
    if len(capture) != 8 + MTP_BYTES or capture[:8] != b"J37M\x01\x06\x02\x01":
        raise ValueError("Expected a J37M v1 dump from JD79668 REV 06 02 01")
    mtp = capture[8:]
    thresholds = list(mtp[3:19])
    if mtp[1] != 0xA5 or thresholds[-1] != 0x7F or thresholds != sorted(thresholds):
        raise ValueError("Unrecognized ID37 MTP temperature header")
    thresholds = thresholds[:thresholds.index(0x7F) + 1]
    goal = 2 + len(thresholds) * RECORD_BYTES
    word = int.from_bytes(mtp[:0xF00], "little")
    cursor = MTP_STREAM_BIT
    out = bytearray()

    def take(count):
        nonlocal cursor
        if cursor + count > 0xF00 * 8:
            raise ValueError("ID37 LZSS data ends before the final band")
        result = (word >> cursor) & ((1 << count) - 1)
        cursor += count
        return result

    # BWRY MTP container: LSB-first, 0 = 8-bit literal, 1 = length then distance.
    while len(out) < goal:
        if not take(1):
            out.append(take(8))
            continue
        length = take(8) + 3
        distance = take(14)
        if not 0 < distance <= len(out) or len(out) + length > goal:
            raise ValueError("Invalid ID37 LZSS back-reference")
        for _ in range(length):
            out.append(out[-distance])
    if out[:2] != b"\x02\x14":
        raise ValueError("Unexpected ID37 waveform stream prefix")

    bands = {f"band_{i:02d}_upper_{threshold:03d}": bytes(out[2 + i * RECORD_BYTES:2 + (i + 1) * RECORD_BYTES])
             for i, threshold in enumerate(thresholds)}
    return bands, cursor


def compare_readback(capture, bands):
    if len(capture) != 8 + READ_BYTES or capture[:5] != b"J37L\x01":
        raise ValueError("Expected an ID37 J37L v1 register readback")
    revision = capture[5:8]
    if revision not in (b"\x03\x02\x01", b"\x06\x02\x01"):
        raise ValueError("Unsupported JD79668 controller revision")
    if not bands or any(len(data) != RECORD_BYTES for data in bands.values()):
        raise ValueError("Each decoded band must be exactly 535 bytes")

    raw = capture[8:]
    single_record = raw[0] == 0 and not any(raw[1 + RECORD_BYTES:])
    results = set()
    if single_record:
        packet = raw[1:1 + RECORD_BYTES]
        for name, band in bands.items():
            if packet == band:
                results.add((name, "single_535_with_dummy", 1, "full"))
            elif packet[SETUP_BYTES:] == band[SETUP_BYTES:]:
                results.add((name, "single_535_with_dummy", 1, "body_only"))

    cycles = {}
    for start in range(3):
        first = raw[start:start + CYCLE_BYTES]
        second = raw[start + CYCLE_BYTES:start + 2 * CYCLE_BYTES]
        if first == second and len(set(first)) > 1:
            cycles[start] = first

    for start, cycle in cycles.items():
        # Published x4 repair uses the preceding wire byte's bit 0. Two matching
        # cycles make the previous byte at the wrap boundary available as well.
        repaired = bytes((byte & 0xFE) | (cycle[i - 1] & 1) for i, byte in enumerate(cycle))
        for method, values in (("raw", cycle), ("x4_bit0_repair", repaired)):
            doubled = values + values
            for rotation in range(CYCLE_BYTES):
                packet = doubled[rotation:rotation + RECORD_BYTES]
                offset = (start + rotation) % CYCLE_BYTES
                for name, band in bands.items():
                    if packet == band:
                        results.add((name, method, offset, "full"))
                    elif packet[SETUP_BYTES:] == band[SETUP_BYTES:]:
                        results.add((name, method, offset, "body_only"))

    return {
        "revision": revision.hex(" "),
        "capture_sha256": sha256(capture).hexdigest(),
        "single_535_zero_padded_framing": single_record,
        "matching_536_byte_cycles_start_offsets": list(cycles),
        "compared_bands": {name: sha256(data).hexdigest() for name, data in bands.items()},
        "matches": [
            {"band": name, "method": method, "start_modulo_536": offset, "match": match}
            for name, method, offset, match in sorted(results)
        ],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("bands", nargs="*", type=Path, help="decoded 535-byte bands from the matching panel's MTP")
    parser.add_argument("--mtp", type=Path, help="decode a J37M v1 dump from this panel instead of supplying bands")
    args = parser.parse_args()
    if bool(args.mtp) == bool(args.bands):
        parser.error("Supply either --mtp or one or more decoded bands")
    try:
        if args.mtp:
            mtp = args.mtp.read_bytes()
            bands, stream_end_bit = decode_mtp_bands(mtp)
        else:
            bands = {str(path): path.read_bytes() for path in args.bands}
        capture = args.capture.read_bytes()
        report = compare_readback(capture, bands)
        if args.mtp:
            if mtp[5:8] != capture[5:8]:
                raise ValueError("The MTP dump and register readback have different revisions")
            report["mtp_sha256"] = sha256(mtp).hexdigest()
            report["mtp_band_stream_end_bit"] = stream_end_bit
        print(json.dumps(report, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
