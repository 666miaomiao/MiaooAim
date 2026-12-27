#!/usr/bin/env python3
"""Decode a Saleae digital CSV for the JD79668AA LUT investigation.

This is a read-only capture decoder. It does not generate controller writes.
"""

import argparse
import csv
from dataclasses import dataclass, field
import hashlib
import json
import math
from pathlib import Path


RELATED_WAVEFORM_BYTES = 535
RELATED_SETUP_BYTES = 7
RELATED_BANK_BYTES = 88
ANALOG_SETUP_REGISTERS = (0x01, 0x30, 0x82)


@dataclass
class Command:
    address: int
    time: float
    data: bytearray = field(default_factory=bytearray)


def samples(stream, channels):
    """Read timestamped digital levels rather than an analyzer's SPI byte export."""
    reader = csv.DictReader(stream)
    fields = reader.fieldnames or []
    selected = ["Time [s]", *channels]
    if len(set(selected)) != len(selected) or any(fields.count(name) != 1 for name in selected):
        raise ValueError("Expected distinct Time [s], CS, SCLK, SDA and D/C columns")
    previous_time = -math.inf
    terminal_gap = False
    for row in reader:
        time = float(row["Time [s]"])
        if not math.isfinite(time) or time <= previous_time:
            raise ValueError(f"Line {reader.line_num}: timestamps must increase")
        previous_time = time
        levels = [row[name] for name in channels]
        if all(level == "X" for level in levels):
            terminal_gap = True
            continue
        if terminal_gap or any(level not in {"0", "1"} for level in levels):
            raise ValueError(f"Line {reader.line_num}: digital channels have a gap")
        yield (time, *map(int, levels))


def decode(stream, cs, clock, sda, dc, reset=None):
    """Decode active-low CS, mode 0 and MSB first. D/C separates opcodes from data."""
    channels = [cs, clock, sda, dc] + ([reset] if reset else [])
    previous = None
    commands = []
    command = None
    bits = value = byte_dc = 0
    for record in samples(stream, channels):
        time, cs_now, clock_now, bit, dc_now, *reset_level = record
        if previous is None:
            if cs_now != 1:
                raise ValueError("Capture started mid-transaction. Include the idle bus before the first command")
            previous = record
            continue
        _, old_cs, old_clock, old_sda, old_dc, *old_reset = previous
        previous = record
        if reset_level and reset_level[0] == 0:
            if old_reset[0] == 1:
                commands.append(None)
                command = None
            bits = value = 0
            continue
        if bits and dc_now != byte_dc:
            raise ValueError(f"{time}s: D/C changed during a byte")
        if cs_now == 1 and bits:
            raise ValueError(f"{time}s: CS released inside a byte")
        if not old_clock and clock_now and (not old_cs or not cs_now):
            if old_cs != cs_now or old_dc != dc_now or old_sda != bit:
                raise ValueError(f"{time}s: clock and control or SDA changed together. Capture at a higher sample rate")
            if bits == 0:
                byte_dc = dc_now
            value = (value << 1) | bit
            bits += 1
            if bits == 8:
                if byte_dc == 0:
                    command = Command(value, time)
                    commands.append(command)
                elif command is None:
                    raise ValueError(f"{time}s: data arrived before its command")
                else:
                    command.data.append(value)
                bits = value = 0
    if previous is None or bits or previous[1] != 1:
        raise ValueError("Capture contains no samples or ends mid-transaction")
    if not any(commands):
        raise ValueError("Capture contains no decoded commands")
    return commands


def describe_related_waveform(data, registers):
    """Compare the observed wire data to the scheme used on Nebular 154/266."""
    header = data[:RELATED_SETUP_BYTES]
    expected = {
        0x01: bytes([0x07]) + header[:5],
        0x30: bytes([header[6]]),
        0x82: bytes([header[5] ^ 0x80]),
    }
    setup = {}
    for address, payload in expected.items():
        observed = registers.get(address)
        setup[f"0x{address:02x}"] = {
            "expected_hex": payload.hex(" "),
            "observed_hex": None if observed is None else observed.hex(" "),
            "matches": None if observed is None else observed == payload,
        }
    banks = [data[i:i + RELATED_BANK_BYTES] for i in
             range(RELATED_SETUP_BYTES, RELATED_WAVEFORM_BYTES, RELATED_BANK_BYTES)]
    return {
        "scope": "Nebular Pro-154Q-N / Pro-266Q-N reference; panel compatibility unverified",
        "header_hex": header.hex(" "),
        "setup_before_write": setup,
        "bank_sha256": [hashlib.sha256(bank).hexdigest() for bank in banks],
    }


def analyze(commands, has_reset):
    """Report what the trace shows; an opcode match does not establish the LUT schema."""
    source = "unknown"
    writes = []
    pending_lut = []
    frames = []
    image = None
    image_lut = []
    image_source = "unknown"
    analog_setup = {}
    for command in commands:
        if command is None:
            source = "unknown"
            image = None
            pending_lut = []
            analog_setup.clear()
            continue
        if command.address == 0x00:
            source = (
                ("register" if command.data[1] & 0x80 else "mtp")
                if len(command.data) == 2 else "unknown"
            )
        elif command.address in ANALOG_SETUP_REGISTERS:
            analog_setup[command.address] = bytes(command.data)
        elif command.address == 0x20:
            write = {
                "time_s": command.time,
                "psr_at_write": source,
                "length": len(command.data),
                "data_hex": command.data.hex(" "),
                "sha256": hashlib.sha256(command.data).hexdigest(),
                "frame": None,
            }
            if len(command.data) == RELATED_WAVEFORM_BYTES:
                write["related_535_layout"] = describe_related_waveform(bytes(command.data), analog_setup)
            writes.append(write)
            pending_lut.append(len(writes) - 1)
        elif command.address == 0x10:
            image = command
            image_source = source
            image_lut = pending_lut
            pending_lut = []
        elif image is not None and is_refresh(command):
            frame = {
                "time_s": command.time,
                "image_time_s": image.time,
                "image_bytes": len(image.data),
                "refresh_opcode": f"0x{command.address:02x}",
                "psr_at_image": image_source,
                "psr_at_refresh": source,
                "writes_0x20_before_image": image_lut,
            }
            frames.append(frame)
            for index in image_lut:
                writes[index]["frame"] = len(frames) - 1
            image = None

    has_candidate = any(
        entry["length"] > 0
        and entry["frame"] is not None
        and frames[entry["frame"]]["image_bytes"] == 30000
        and frames[entry["frame"]]["psr_at_image"] == "register"
        and frames[entry["frame"]]["psr_at_refresh"] == "register"
        for entry in writes
    )
    return {
        "reset_channel_observed": has_reset,
        "commands": [
            None if command is None else {
                "opcode": f"0x{command.address:02x}",
                "time_s": command.time,
                "data_bytes": len(command.data),
                "data_prefix_hex": command.data[:16].hex(" "),
            }
            for command in commands
        ],
        "writes_0x20": writes,
        "frames_before_refresh": frames,
        "register_write_candidate": has_candidate,
        "waveform_layout_confirmed": False,
    }


def is_refresh(command):
    # JD79668AA section 8.2.10: both documented AUTO codes include refresh.
    return (command.address == 0x12 and command.data == b"\x00") or (
        command.address == 0x17 and command.data in (b"\xa5", b"\xa7")
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--cs", default="Channel 0")
    parser.add_argument("--clock", default="Channel 1")
    parser.add_argument("--sda", default="Channel 2")
    parser.add_argument("--dc", default="Channel 3")
    parser.add_argument("--reset", help="optional active-low RESET column")
    args = parser.parse_args()
    try:
        with args.capture.open(encoding="utf-8-sig", newline="") as stream:
            commands = decode(stream, args.cs, args.clock, args.sda, args.dc, args.reset)
        print(json.dumps(analyze(commands, bool(args.reset)), indent=2, allow_nan=False))
    except (OSError, ValueError, TypeError, csv.Error) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
