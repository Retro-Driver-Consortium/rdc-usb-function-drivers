#!/usr/bin/env python3
"""Write an LE port driver with one native Win9x version resource."""

# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
from pathlib import Path
import struct

WIN32_NULL_RECORD = struct.pack("<II4H", 0, 32, 0xffff, 0, 0xffff, 0) + bytes(16)
WIN16_HEADER = struct.Struct("<BHBHHI")
WIN16_VERSION_ID = (0xff, 16, 0xff, 1)
LE_WINRES = 0xb8  # IMAGE_VXD_HEADER.e32_winresoff and e32_winreslen


def align4(size):
    return (size + 3) & ~3


def ansi_block(data, offset, limit, depth=0):
    if depth > 3 or offset + 6 > limit:
        raise ValueError("invalid VERSIONINFO block nesting or header")
    length, value_length, kind = struct.unpack_from("<HHH", data, offset)
    end = offset + length
    if length < 8 or end > limit or kind not in (0, 1):
        raise ValueError("invalid VERSIONINFO block size or type")

    key_start = offset + 6
    for key_end in range(key_start, end - 1, 2):
        if data[key_end:key_end + 2] == b"\0\0":
            break
    else:
        raise ValueError("unterminated VERSIONINFO key")
    key = data[key_start:key_end].decode("utf-16-le").encode("ascii")
    value_start = align4(key_end + 2)
    value_end = value_start + value_length * (2 if kind else 1)
    if value_end > end:
        raise ValueError("truncated VERSIONINFO value")
    value = data[value_start:value_end]
    if kind:
        value = value.decode("utf-16-le").encode("ascii")

    # The Win16 format has no wType. Text lengths count bytes, and the
    # zero padding before values and between siblings is outside leaf lengths.
    block = bytearray(4) + key + b"\0"
    block.extend(bytes(align4(len(block)) - len(block)))
    block.extend(value)
    child = align4(value_end)
    while child < end:
        next_block, child_end = ansi_block(data, child, end, depth + 1)
        block.extend(bytes(align4(len(block)) - len(block)))
        block.extend(next_block)
        child = align4(child_end)
    struct.pack_into("<HH", block, 0, len(block), len(value))
    return block, end


def win16_resource(resource):
    if resource.startswith(WIN32_NULL_RECORD):
        # RC writes a null entry followed by one ordinal VERSIONINFO entry.
        size, header_size, type_tag, kind, name_tag, name = struct.unpack_from(
            "<II4H", resource, len(WIN32_NULL_RECORD))
        start = len(WIN32_NULL_RECORD) + header_size
        end = start + size
        if (header_size != 32 or (type_tag, kind, name_tag, name) != (0xffff, 16, 0xffff, 1)
                or len(resource) not in (end, align4(end))):
            raise ValueError("expected a Win32 .res with only VERSIONINFO 1")
        flags, = struct.unpack_from("<H", resource, len(WIN32_NULL_RECORD) + 20)
        payload, block_end = ansi_block(resource, start, end)
        if block_end != end:
            raise ValueError("unexpected bytes after VERSIONINFO")
        resource = WIN16_HEADER.pack(*WIN16_VERSION_ID, flags, len(payload)) + payload

    # An RC16 resource is already the record ADRC2VXD copies into the VxD.
    tag, kind, name_tag, name, _, size = WIN16_HEADER.unpack_from(resource)
    payload = resource[WIN16_HEADER.size:]
    length, fixed_size, key, signature = struct.unpack_from("<HH16sI", payload)
    if ((tag, kind, name_tag, name) != WIN16_VERSION_ID or size != len(payload)
            or length != size or size < 20 + 52
            or (fixed_size, key, signature) != (52, b"VS_VERSION_INFO\0", 0xfeef04bd)):
        raise ValueError("expected a Win16 .res with only VERSIONINFO 1")
    return resource


def attach_version(image, resource):
    if image[:2] != b"MZ":
        raise ValueError("expected an MZ header")
    le, = struct.unpack_from("<I", image, 0x3c)
    if le < 0x40 or image[le:le + 4] != b"LE\0\0" or le + 0xc4 > len(image):
        raise ValueError("expected a little-endian LE VxD header")
    if struct.unpack_from("<II", image, le + LE_WINRES) != (0, 0):
        raise ValueError("linked VxD already has a version resource")

    # ADRC2VXD appends at EOF, even when the file offset is unaligned.
    result = bytearray(image)
    struct.pack_into("<II", result, le + LE_WINRES, len(image), len(resource))
    result.extend(resource)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path, help="linked LE image without a version resource")
    parser.add_argument("resource", type=Path, help="Win32 or Win16 RC .res containing VERSIONINFO 1")
    parser.add_argument("output", type=Path, help="output PDR path")
    args = parser.parse_args()
    try:
        if args.output.resolve() in (args.image.resolve(), args.resource.resolve()):
            raise ValueError("the output must differ from both inputs")
        resource = win16_resource(args.resource.read_bytes())
        args.output.write_bytes(attach_version(args.image.read_bytes(), resource))
    except (OSError, ValueError, struct.error) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
