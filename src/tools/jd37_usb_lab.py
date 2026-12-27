#!/usr/bin/env python3
"""Operate the opt-in ID37 lab endpoint over the board's USB serial connection."""

import argparse
import base64
import binascii
import hashlib
import json
from pathlib import Path
import time
import zlib

PREFIX = b"@JD37 "
MAX_LINE = 8192
CAPTURE_BYTES = 1074
CAPTURE_STAGES = {"stock", "standby", "powered"}
IMAGE_BYTES = 60000
IMAGE_WINDOW_BYTES = 512
IMAGE_MAX_CODE = 12
IMAGE8_BYTES = 120000
IMAGE8_MAX_CODE = 31
TONE_STAGES = {"TONES8": 5, "IMAGE8": 5, "TONES16": 10}


def check_tone_result(message, command):
    expected = TONE_STAGES[command]
    counts = [message.get(key) for key in ("stage_count", "attempted", "matched", "completed")]
    times = message.get("refresh_ms")
    if (any(type(n) is not int or n != expected for n in counts) or
            not isinstance(times, list) or len(times) != expected or
            any(type(ms) is not int or not 0 < ms < 2000 for ms in times)):
        count_word = "five" if expected == 5 else "ten"
        raise ValueError(f"{command} lacks {count_word} complete verified refreshes")


def usb_port(name, expected_serial):
    from serial.tools import list_ports

    for entry in list_ports.comports():
        if entry.device.casefold() == name.casefold() and (entry.vid, entry.pid) == (0x303A, 0x1001):
            if (entry.serial_number or "").casefold() == expected_serial.casefold():
                return entry.device
    raise ValueError(f"{name} did not identify as the expected ESP32 USB Serial/JTAG device")


def messages(port, deadline):
    pending = bytearray()
    while time.monotonic() < deadline:
        data = port.read(min(port.in_waiting or 1, MAX_LINE))
        if not data:
            continue
        pending.extend(data)
        while b"\n" in pending:
            end = pending.index(b"\n")
            line = bytes(pending[:end])
            del pending[:end + 1]
            marker = line.find(PREFIX)
            if marker < 0:
                continue
            try:
                value = json.loads(line[marker + len(PREFIX):])
            except (ValueError, UnicodeError) as error:
                raise ValueError("Malformed USB lab response") from error
            if not isinstance(value, dict):
                raise ValueError("USB lab response must be an object")
            yield value
        if len(pending) > MAX_LINE:
            raise ValueError("USB lab response exceeded the line limit")


def run_command(port, command, timeout):
    port.write(f"\nJD37 {command}\n".encode("ascii"))
    port.flush()
    for message in messages(port, time.monotonic() + timeout):
        if command == "STATUS" and message.get("event") == "status":
            yield message
            return
        if message.get("event") == "result":
            if str(message.get("command", "")).upper() != command:
                raise ValueError("Unexpected command in final USB lab reply")
            if command in TONE_STAGES and message.get("err") == "ESP_OK":
                check_tone_result(message, command)
            yield message
            return
        yield message
    raise TimeoutError(f"USB lab did not finish {command}")


def load_image(path, command="IMAGE"):
    frame = path.read_bytes()
    if command == "IMAGE8":
        if len(frame) != IMAGE8_BYTES or max(frame) > IMAGE8_MAX_CODE:
            raise ValueError("IMAGE8 needs 120000 byte indices 0..31")
    elif len(frame) != IMAGE_BYTES or any(byte >> 4 > IMAGE_MAX_CODE or (byte & 15) > IMAGE_MAX_CODE for byte in frame):
        raise ValueError("IMAGE needs 60000 bytes of packed levels 0..12 (high nibble first)")
    return frame


def run_image(port, frame, timeout, command="IMAGE"):
    checksum = f"{zlib.crc32(frame):08x}"
    max_code = max(frame) if command == "IMAGE8" else max(max(byte >> 4, byte & 15) for byte in frame)
    deadline = time.monotonic() + timeout
    port.write(f"\nJD37 {command} {len(frame)} {checksum}\n".encode("ascii"))
    port.flush()
    sent_bytes = 0
    received = False
    for message in messages(port, deadline):
        event = message.get("event")
        if event in ("receive", "received"):
            if (message.get("command") != command or message.get("length") != len(frame)
                    or message.get("crc32") != checksum or message.get("window") != IMAGE_WINDOW_BYTES):
                raise ValueError("USB image acknowledgement differs from the requested frame")
            # Original five-shade lab firmware omitted max_code.
            supported = message.get("max_code", 4)
            if type(supported) is not int or supported < max_code or (command == "IMAGE8" and supported != IMAGE8_MAX_CODE):
                if event == "receive":
                    port.write(b"\n")
                raise ValueError(f"Device palette does not include image code {max_code}")
            if event == "received":
                if sent_bytes != len(frame) or received:
                    raise ValueError("Unexpected image receipt")
                received = True
        if event in ("receive", "window"):
            if event == "receive" and sent_bytes != 0:
                raise ValueError("Duplicate image upload request")
            if event == "window" and (message.get("command") != command or not sent_bytes
                                      or message.get("offset") != sent_bytes or sent_bytes >= len(frame)):
                raise ValueError("Unexpected USB image window offset")
            part = frame[sent_bytes:sent_bytes + IMAGE_WINDOW_BYTES]
            chunk = part.hex().upper().encode("ascii")
            if time.monotonic() >= deadline or port.write(chunk) != len(chunk):
                raise TimeoutError("Incomplete USB image transfer")
            sent_bytes += len(part)
            if sent_bytes == len(frame):
                port.write(b"\n")
            if event == "window":
                continue
        if event == "result":
            if message.get("command") != command:
                raise ValueError("Unexpected command in final USB image reply")
            if message.get("err") == "ESP_OK":
                if not received:
                    raise ValueError("Image success reply lacks verified transfer")
                if command == "IMAGE8":
                    check_tone_result(message, command)
                elif not (message.get("readback_matched") and message.get("refresh_complete")):
                    raise ValueError("Image success reply lacks verified transfer or refresh")
            yield message
            return
        yield message
    raise TimeoutError(f"USB lab did not finish {command}")


def record_capture(message, output):
    stage = message.get("stage")
    if stage not in CAPTURE_STAGES:
        raise ValueError(f"Unknown USB LUT capture stage {stage!r}")
    details = {key: value for key, value in message.items() if key != "base64"}
    if not message.get("captured"):
        return details
    try:
        raw = base64.b64decode(message["base64"], validate=True)
    except (binascii.Error, KeyError, ValueError) as error:
        raise ValueError(f"Invalid {stage} capture") from error
    if len(raw) != CAPTURE_BYTES or message.get("length") != CAPTURE_BYTES:
        raise ValueError(f"Incorrect {stage} capture length")
    details["sha256"] = hashlib.sha256(raw).hexdigest()
    if output is not None:
        target = output / f"{stage}.bin"
        target.write_bytes(raw)
        details["file"] = target.name
    return details


def main():
    import serial

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("status", "probe", "draw", "image", "tones8", "tones16", "image8"))
    parser.add_argument("--port", required=True)
    parser.add_argument("--usb-serial", required=True)
    parser.add_argument("--output", type=Path, help="new directory for captures and replies")
    parser.add_argument("--timeout", type=float, help="seconds to wait for a reply")
    parser.add_argument("--image", type=Path, help="image: packed 4bpp indices 0..12; image8: byte indices 0..31")
    args = parser.parse_args()
    if args.command == "probe" and not args.output:
        parser.error("--output is required for a probe")
    if (args.command in ("image", "image8")) != bool(args.image):
        parser.error("image/image8 commands require --image; other commands do not accept it")
    if args.timeout is not None and not 0 < args.timeout <= 180:
        parser.error("--timeout must be between 0 and 180 seconds")

    seen = []
    terminal = None
    folder_ready = False
    port = serial.Serial(baudrate=115200, timeout=0.2, write_timeout=3)
    try:
        frame = load_image(args.image, args.command.upper()) if args.image else None
        port.port = usb_port(args.port, args.usb_serial)
        port.dtr = False
        port.rts = False
        if args.output is not None:
            args.output.mkdir(parents=True, exist_ok=False)
            folder_ready = True
        port.open()
        port.reset_input_buffer()
        timeout = args.timeout or (8 if args.command == "status" else 100)
        command = args.command.upper()
        replies = run_image(port, frame, timeout, command) if frame is not None else run_command(port, command, timeout)
        for message in replies:
            if message.get("event") == "capture":
                message = record_capture(message, args.output)
            if message.get("event") in ("status", "result"):
                terminal = message
            seen.append(message)
            print(json.dumps(message, ensure_ascii=False), flush=True)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    finally:
        port.close()
        if folder_ready:
            (args.output / "receipt.json").write_text(json.dumps(seen, indent=2) + "\n", encoding="utf-8")
    return 0 if terminal and (terminal.get("event") == "status" or terminal.get("err") == "ESP_OK") else 2


if __name__ == "__main__":
    raise SystemExit(main())
