#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Marker-gated Sony media-scanner patch ("Fast Boot").

This is the small binary-patch half of WLKMN Studio's Fast Boot mod, adapted
from Dexxzy/wlkmnstudio (wlkmnstudio/formats/mediastore.py, MIT).  It only
edits a stock libMediaStoreService.so that matches the tested MD5; no Sony
binary is stored in this repository.

Normal boot: no /data/wlkmn_rescan marker -> the media crawl is skipped.
USB transfer: a watcher in tools/remix_boot.sh sets the marker when /contents
is removed after having been mounted -> the next scan crawls and indexes it.
"""
import argparse
import hashlib
import struct
from pathlib import Path

MARKER_PATH = "/data/wlkmn_rescan"

# The scanner patch is tied to the exact MD5 of the Walkman One
# libMediaStoreService.so build (also found on the reference NW-ZX300A and the
# tested NW-A50 build).
KNOWN_BUILDS = {
    "d3268ccc423d8369043a378ba26ebe0b": {
        "callsite": 0x134a8,   # `bl <crawl>` inside the scan worker
        "cave": 0x1d4168,      # unused 4-aligned code cave in .text
        "crawl": 0x21534,      # original crawl function
        "unlink_plt": 0xcfa4,  # unlink() PLT stub (ARM)
    },
}
GATED_BUILDS = {
    "6199936247993fcac26fec6950e7da12": "gated NW-A50 WM1 build",
}
_CALLSITE_SIG = bytes.fromhex("0ef044f8")

# Thumb stub: push {r0-r3,lr}; adr r0,marker; <blx unlink>; cmp r0,#0;
# pop {r0-r3,lr}; beq skip; movs r0,#0; bx lr; skip: <b.w crawl>;
# marker: "/data/wlkmn_rescan\0".  Branches are filled in by _build_stub.
_STUB_CODE = bytes.fromhex("0fb505a000bf00bf0028bde80f4001d00020704700bf00bf")
_OFF_BLX = 0x04
_OFF_BW = 0x14
_OFF_STR = 0x18


def _jbits(i1, i2, s):
    return ((i1 ^ 1) ^ s) & 1, ((i2 ^ 1) ^ s) & 1


def _enc_bl(addr, target):
    """Thumb -> Thumb BL (T1)."""
    imm = target - (addr + 4)
    s = (imm >> 24) & 1
    i1 = (imm >> 23) & 1
    i2 = (imm >> 22) & 1
    j1, j2 = _jbits(i1, i2, s)
    return struct.pack(
        "<HH",
        0xF000 | (s << 10) | ((imm >> 12) & 0x3FF),
        0xD000 | (j1 << 13) | (j2 << 11) | ((imm >> 1) & 0x7FF),
    )


def _enc_blx(addr, target):
    """Thumb -> ARM BLX (target must be 4-aligned)."""
    base = (addr + 4) & ~3
    imm = target - base
    s = (imm >> 24) & 1
    i1 = (imm >> 23) & 1
    i2 = (imm >> 22) & 1
    j1, j2 = _jbits(i1, i2, s)
    return struct.pack(
        "<HH",
        0xF000 | (s << 10) | ((imm >> 12) & 0x3FF),
        0xC000 | (j1 << 13) | (j2 << 11) | (((imm >> 2) & 0x3FF) << 1),
    )


def _enc_bw(addr, target):
    """Thumb B.W (T4)."""
    imm = target - (addr + 4)
    s = (imm >> 24) & 1
    i1 = (imm >> 23) & 1
    i2 = (imm >> 22) & 1
    j1, j2 = _jbits(i1, i2, s)
    return struct.pack(
        "<HH",
        0xF000 | (s << 10) | ((imm >> 12) & 0x3FF),
        0x9000 | (j1 << 13) | (j2 << 11) | ((imm >> 1) & 0x7FF),
    )


def _build_stub(cave, unlink_plt, crawl):
    body = bytearray(_STUB_CODE) + MARKER_PATH.encode() + b"\x00"
    body[_OFF_BLX:_OFF_BLX + 4] = _enc_blx(cave + _OFF_BLX, unlink_plt)
    body[_OFF_BW:_OFF_BW + 4] = _enc_bw(cave + _OFF_BW, crawl)
    return bytes(body)


def is_gated(so_bytes):
    """True for a known gated build, False for a recognized stock build, None unknown."""
    md5 = hashlib.md5(so_bytes).hexdigest()
    if md5 in GATED_BUILDS:
        return True
    offsets = KNOWN_BUILDS.get(md5)
    if offsets is None:
        return None
    return so_bytes[offsets["callsite"]:offsets["callsite"] + 4] != _CALLSITE_SIG


def build_gated_service(stock_bytes):
    """Return the patched bytes, or raise ValueError if this build is not recognized."""
    data = bytearray(stock_bytes)
    md5 = hashlib.md5(bytes(data)).hexdigest()
    offsets = KNOWN_BUILDS.get(md5)
    if offsets is None:
        raise ValueError(
            "libMediaStoreService.so build not recognized (md5 %s...); "
            "only the tested Walkman One build is supported" % md5[:8]
        )
    if data[offsets["callsite"]:offsets["callsite"] + 4] != _CALLSITE_SIG:
        raise ValueError("scan-worker crawl call signature mismatch; refusing to patch")
    stub = _build_stub(offsets["cave"], offsets["unlink_plt"], offsets["crawl"])
    if any(byte != 0 for byte in data[offsets["cave"]:offsets["cave"] + len(stub)]):
        raise ValueError("code cave is not empty; refusing to patch")
    data[offsets["cave"]:offsets["cave"] + len(stub)] = stub
    data[offsets["callsite"]:offsets["callsite"] + 4] = _enc_bl(
        offsets["callsite"], offsets["cave"]
    )
    return bytes(data)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    check = sub.add_parser("check", help="identify a stock or gated library")
    check.add_argument("input", type=Path)

    patch = sub.add_parser("patch", help="build a gated library from a matching stock library")
    patch.add_argument("stock", type=Path)
    patch.add_argument("output", type=Path)

    args = parser.parse_args(argv)
    if args.command == "check":
        data = args.input.read_bytes()
        digest = hashlib.md5(data).hexdigest()
        state = is_gated(data)
        if state is True:
            print("%s gated (%s)" % (digest, GATED_BUILDS.get(digest, "known build")))
            return 0
        if state is False:
            print("%s recognized stock" % digest)
            return 0
        print("%s unknown stock build; refusing to use" % digest)
        return 1

    try:
        output = build_gated_service(args.stock.read_bytes())
    except (OSError, ValueError) as exc:
        print("Unable to patch: %s" % exc)
        return 1
    digest = hashlib.md5(output).hexdigest()
    if digest not in GATED_BUILDS:
        print("Internal error: unexpected gated md5 %s" % digest)
        return 1
    args.output.write_bytes(output)
    print("Patched %s (%d bytes, md5 %s)" % (args.output, len(output), digest))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
