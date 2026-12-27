#!/usr/bin/env python3
"""Partition table parser with strict validation (ESP-IDF compatible)."""
import hashlib
import struct


# Official ESP-IDF format: magic (2B) + type (1B) + subtype (1B) + offset (4B) + size (4B) + label (16B) + flags (4B) = 32B
MAGIC_BYTES = b'\xaa\x50'
PT_MAGIC_MD5 = b'\xeb\xeb'
STRUCT_FORMAT = '<2sBBLL16sL'  # Same as gen_esp32part.py

APP_TYPE = 0x00
DATA_TYPE = 0x01
SUBTYPE_FACTORY = 0x00
SUBTYPE_NVS = 0x02
SUBTYPE_PHY = 0x01
SUBTYPE_COREDUMP = 0x03
SUBTYPE_SPIFFS = 0x82
LAYOUT_ID = 'single-app-5m-v2'


class PartitionEntry:
    def __init__(self, magic, ptype, subtype, offset, size, label, flags):
        self.magic = magic
        self.type = ptype
        self.subtype = subtype
        self.offset = offset
        self.size = size
        self.label = label
        self.flags = flags

    def __repr__(self):
        return f'Partition({self.label}, type={self.type}, subtype={self.subtype:#x}, offset={self.offset:#x}, size={self.size:#x})'


def parse_partition_table(data, require_md5=False):
    """Parse ESP32 partition table with full validation.

    Args:
        data: Partition table binary data
        require_md5: If True, MD5 terminator is required. If False, MD5 is optional
                    but will be validated if present.

    Returns list of PartitionEntry objects.
    Raises ValueError for any invalid/corrupted table.
    """
    if len(data) < 32:
        raise ValueError('Partition table too short')
    if len(data) % 32:
        raise ValueError('Partition table length must be a multiple of 32 bytes')

    entries = []
    seen_labels = set()
    offset = 0
    found_md5 = False
    terminated = False

    while offset + 32 <= len(data):
        chunk = data[offset:offset+32]

        # Check for MD5 terminator (0xEBEB magic)
        if chunk[0:2] == PT_MAGIC_MD5:
            # MD5 header must be: 0xEBEB + 14 bytes of 0xFF + 16 bytes MD5
            if chunk[2:16] != b'\xff' * 14:
                raise ValueError(f'MD5 header has invalid padding at offset {offset:#x}')

            stored_md5 = chunk[16:32]
            computed = hashlib.md5(data[:offset]).digest()
            if stored_md5 != computed:
                raise ValueError('Partition table MD5 mismatch')

            found_md5 = True
            terminated = True

            # After MD5 entry, rest must be 0xFF until end or proper termination
            remaining = data[offset+32:]
            if remaining and remaining != b'\xff' * len(remaining):
                raise ValueError('Partition table has non-padding data after MD5')
            break

        # Check for end marker (all 0xFF)
        if chunk == b'\xff' * 32:
            terminated = True
            # If we see 0xFF terminator, rest must be all 0xFF
            remaining = data[offset+32:]
            if remaining and remaining != b'\xff' * len(remaining):
                raise ValueError('Partition table has non-padding data after 0xFF terminator')
            break

        # Parse entry using official format
        try:
            magic, ptype, subtype, poffset, psize, label_bytes, flags = struct.unpack(STRUCT_FORMAT, chunk)
        except struct.error as e:
            raise ValueError(f'Failed to parse partition entry at offset {offset:#x}: {e}')

        # Must be valid partition entry
        if magic != MAGIC_BYTES:
            raise ValueError(f'Invalid partition magic at offset {offset:#x}: {magic.hex()}')

        label = label_bytes.split(b'\0', 1)[0]

        # Validate label
        try:
            label_str = label.decode('ascii')
        except UnicodeDecodeError:
            raise ValueError(f'Non-ASCII partition label at offset {offset:#x}')

        if not label_str:
            raise ValueError(f'Empty partition label at offset {offset:#x}')

        if label_str in seen_labels:
            raise ValueError(f'Duplicate partition label: {label_str}')
        seen_labels.add(label_str)

        # Validate ranges
        if poffset % 4096 != 0:
            raise ValueError(f'Partition {label_str} offset {poffset:#x} not aligned to 4KB')

        if psize == 0:
            raise ValueError(f'Partition {label_str} has zero size')

        if poffset + psize > 0x1000000:  # 16MB
            raise ValueError(f'Partition {label_str} exceeds flash bounds: {poffset:#x}+{psize:#x}')

        # Check for overlaps with previous entries
        for prev in entries:
            if not (poffset >= prev.offset + prev.size or poffset + psize <= prev.offset):
                raise ValueError(f'Partition {label_str} overlaps with {prev.label}')

        # Validate flags (should be 0 for standard partitions)
        if flags != 0:
            raise ValueError(f'Partition {label_str} has non-zero flags: {flags:#x}')

        entry = PartitionEntry(magic, ptype, subtype, poffset, psize, label_str, flags)
        entries.append(entry)
        offset += 32

    if not entries:
        raise ValueError('Partition table contains no valid entries')
    if not terminated:
        raise ValueError('Partition table missing terminator')

    # Check MD5 requirement
    if require_md5 and not found_md5:
        raise ValueError('Partition table missing required MD5 terminator')

    return entries


def validate_single_app_layout(entries):
    """Validate that partition table matches single-app-5m-v2 layout.

    Returns dict of {label: entry} if valid.
    Raises ValueError if layout doesn't match expected structure.
    """
    expected = {
        'nvs': (DATA_TYPE, SUBTYPE_NVS, 0x9000, 0xC000),
        'phy_init': (DATA_TYPE, SUBTYPE_PHY, 0x17000, 0x1000),
        'factory': (APP_TYPE, SUBTYPE_FACTORY, 0x20000, 0x500000),
        'coredump': (DATA_TYPE, SUBTYPE_COREDUMP, 0x520000, 0x20000),
        'fontfs': (DATA_TYPE, SUBTYPE_SPIFFS, 0x540000, 0x2E0000),
        'spiffs': (DATA_TYPE, SUBTYPE_SPIFFS, 0x820000, 0x7E0000),
    }

    result = {}
    for entry in entries:
        if entry.label in result:
            raise ValueError(f'Duplicate partition label: {entry.label}')
        if entry.flags:
            raise ValueError(f'Partition {entry.label} has non-zero flags: {entry.flags:#x}')
        result[entry.label] = entry

    for label, (ptype, subtype, offset, size) in expected.items():
        if label not in result:
            raise ValueError(f'Missing required partition: {label}')
        entry = result[label]
        if (entry.type, entry.subtype, entry.offset, entry.size) != (ptype, subtype, offset, size):
            raise ValueError(f'Partition {label} layout mismatch: expected type={ptype} subtype={subtype:#x} '
                           f'offset={offset:#x} size={size:#x}, got type={entry.type} subtype={entry.subtype:#x} '
                           f'offset={entry.offset:#x} size={entry.size:#x}')

    # No extra partitions allowed
    if set(result.keys()) != set(expected.keys()):
        extra = set(result.keys()) - set(expected.keys())
        raise ValueError(f'Unexpected partitions in single-app layout: {extra}')

    return result


def check_migrate_compatible(old_entries):
    """Check if old partition table is safe to migrate from.

    Only same-layout single-app-5m-v2 upgrades preserve data. Both the old
    9MiB single app and legacy OTA layouts have different data offsets/sizes.
    They require a private backup and an explicitly destructive fresh install.

    Returns dict of data partitions that must be preserved.
    Raises ValueError if migration would corrupt user data.
    """
    # Defend callers that supply entries directly instead of using the parser.
    seen_labels = set()
    for e in old_entries:
        if e.label in seen_labels:
            raise ValueError(f'Duplicate partition label: {e.label}')
        seen_labels.add(e.label)
        if e.flags != 0:
            raise ValueError(f'Partition {e.label} has non-zero flags: {e.flags:#x} (incompatible for migration)')

        # Check for unknown data subtypes (except known ones)
        if e.type == DATA_TYPE:
            known_data_subtypes = {0x00, 0x01, 0x02, 0x03, 0x82}  # otadata, phy, nvs, coredump, spiffs
            if e.subtype not in known_data_subtypes:
                raise ValueError(f'Partition {e.label} has unknown data subtype {e.subtype:#x} (incompatible for migration)')

        # Check for unknown app subtypes
        elif e.type == APP_TYPE:
            known_app_subtypes = {0x00, 0x10, 0x11}  # factory, ota_0, ota_1
            if e.subtype not in known_app_subtypes:
                raise ValueError(f'Partition {e.label} has unknown app subtype {e.subtype:#x} (incompatible for migration)')

        else:
            raise ValueError(f'Partition {e.label} has unknown type {e.type} (incompatible for migration)')

    try:
        return validate_single_app_layout(old_entries)
    except ValueError as error:
        raise ValueError('Old layout is not a known compatible layout for a data-preserving upgrade. '
                         'Only single-app-5m-v2 is accepted; old 9m/OTA data partitions moved. '
                         'Keep the full backup, export needed files/config, then perform an '
                         'explicitly acknowledged fresh install.') from error
