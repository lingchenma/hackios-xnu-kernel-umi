#!/usr/bin/env python3
"""Store a UMI Mach-O as equivalent loader segments, omitting all-zero pages.

The loader clears each segment's vmsize, then copies its filesize bytes. The
transport header is separate from the original header mapped into __TEXT.
"""
import argparse
import itertools
import struct
from pathlib import Path

HEADER = struct.Struct("<8I")
SEGMENT = struct.Struct("<II16sQQQQiiII")
PAGE = 4096
MAX_SPAN = 256 * 1024 * 1024


def commands(blob):
    magic, cpu, _, _, count, size, _, _ = HEADER.unpack_from(blob)
    if magic != 0xfeedfacf or cpu != 0x100000c or size > len(blob) - HEADER.size:
        raise ValueError("expected a 64-bit ARM Mach-O")
    pos = HEADER.size
    for _ in range(count):
        tag, length = struct.unpack_from("<II", blob, pos)
        if length < 8 or pos + length > HEADER.size + size:
            raise ValueError("invalid load command")
        yield tag, blob[pos:pos + length]
        pos += length
    if pos != HEADER.size + size:
        raise ValueError("load command size mismatch")


def segments(blob):
    for tag, cmd in commands(blob):
        if tag == 0x19:
            _, _, name, va, size, offset, length, maxprot, prot, _, _ = SEGMENT.unpack_from(cmd)
            if length > size or offset + length > len(blob):
                raise ValueError("segment outside kernel")
            if size:
                yield name.rstrip(b'\0'), va, size, blob[offset:offset + length], maxprot, prot


def runs(data, vm_size):
    blocks = range(0, len(data), PAGE)
    for zero, indices in itertools.groupby(blocks, lambda i: not any(data[i:i + PAGE])):
        first = last = next(indices)
        for last in indices:
            pass
        end = min(last + PAGE, len(data))
        yield first, end - first, b'' if zero else data[first:end]
    if vm_size > len(data):
        yield len(data), vm_size - len(data), b''


def loaded_image(blob):
    parts = sorted(segments(blob), key=lambda seg: seg[1])
    base = parts[0][1]
    end = max(va + size for _, va, size, *_ in parts)
    if end - base > MAX_SPAN:
        raise ValueError("unexpected kernel extent")
    image = bytearray(end - base)
    previous = base
    for _, va, size, data, *_ in parts:
        if va < previous:
            raise ValueError("overlapping load segments")
        image[va - base:va - base + len(data)] = data
        previous = va + size
    text, = [va for name, va, *_ in parts if name == b'__TEXT']
    thread, = [cmd for tag, cmd in commands(blob) if tag == 5]
    return base, text, thread, image


def compact(source):
    parts = []
    for name, va, size, data, maxprot, prot in segments(source):
        for offset, span, content in runs(data, size):
            parts.append((name if not offset else b'__LOAD', va + offset, span, content, maxprot, prot))
    thread, = [cmd for tag, cmd in commands(source) if tag == 5]
    table_size = len(parts) * SEGMENT.size + len(thread)
    start = (HEADER.size + table_size + PAGE - 1) // PAGE * PAGE
    header = list(HEADER.unpack_from(source))
    header[4:6] = [len(parts) + 1, table_size]
    table = bytearray(HEADER.pack(*header))
    payload = bytearray()
    for name, va, span, content, maxprot, prot in parts:
        table += SEGMENT.pack(0x19, SEGMENT.size, name, va, span,
                              start + len(payload) if content else 0, len(content), maxprot, prot, 0, 0)
        payload.extend(content)
    table.extend(thread)
    result = bytes(table + bytes(start - len(table)) + payload)
    if loaded_image(source) != loaded_image(result):
        raise ValueError("kernel memory, text address or entry state changed")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    packed = compact(args.source.read_bytes())
    with args.output.open("xb") as output:
        output.write(packed)
    print(f"Verified equivalent kernel memory and entry state, {len(packed):,} transport bytes")
