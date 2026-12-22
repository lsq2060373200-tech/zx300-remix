#!/usr/bin/env python3
"""Make a ZX300 boot image stop starting Wampy and start Remix instead.

The installer's first stage still uses the Wampy bootstrap to enable root ADB.
Once that has happened, this tool turns the device's current Wampy boot image
into a Remix-only one without shipping or replacing the Sony kernel:

* init.rc: ``import init.wampy.rc`` -> ``import init.remix.rc``
* init.wampy.rc: renamed/replaced by the short ``init.remix.rc`` service file
* init.hagoromo.rc: the two Wampy-only LD_PRELOAD lines are blanked
* ramdisk gzip and the legacy Android boot header are rebuilt

The cpio file list, modes and sizes do not change: the old Wampy init file is
large enough to hold the Remix service file, so this works without a cpio
writer or model-specific firmware assets.  The kernel is copied byte for byte.
"""
import argparse
import gzip
import hashlib
import json
import struct
from pathlib import Path

MTK_RAMDISK_MAGIC = b"\x88\x16\x88\x58"
WAMPY_INITRC = b"init.wampy.rc"
REMIX_INITRC = b"init.remix.rc"


def align(n, page):
    return (n + page - 1) // page * page


def parse_boot(data):
    if len(data) < 608 or data[:8] != b"ANDROID!":
        raise ValueError("not a complete legacy Android boot image")
    (kernel_size, kernel_addr, ramdisk_size, ramdisk_addr, second_size,
     second_addr, tags_addr, page) = struct.unpack_from("<8I", data, 8)
    if page < 608 or page > 65536 or page & (page - 1):
        raise ValueError("invalid page size")
    if struct.unpack_from("<I", data, 40)[0] != 0:
        raise ValueError("only legacy v0 boot headers are supported")
    ramdisk_offset = page + align(kernel_size, page)
    ramdisk_end = ramdisk_offset + ramdisk_size
    second_offset = ramdisk_offset + align(ramdisk_size, page)
    if not kernel_size or not ramdisk_size or ramdisk_end > len(data):
        raise ValueError("empty or truncated kernel/ramdisk")
    if second_size and second_offset + second_size > len(data):
        raise ValueError("truncated second stage")
    raw = data[ramdisk_offset:ramdisk_end]
    mtk_header = None
    gzip_offset = 0
    if raw[:4] == MTK_RAMDISK_MAGIC:
        if len(raw) < 512:
            raise ValueError("truncated MediaTek ramdisk header")
        declared = struct.unpack_from("<I", raw, 4)[0]
        if declared != len(raw) - 512:
            raise ValueError("MediaTek ramdisk length mismatch")
        mtk_header = raw[:512]
        gzip_offset = 512
    if raw[gzip_offset:gzip_offset + 3] != b"\x1f\x8b\x08":
        raise ValueError("unsupported ramdisk compression")
    cpio = gzip.decompress(raw[gzip_offset:])
    if cpio[:6] not in (b"070701", b"070702"):
        raise ValueError("ramdisk is not a newc cpio archive")
    return {
        "header": bytearray(data[:page]),
        "kernel": data[page:page + kernel_size],
        "second": data[second_offset:second_offset + second_size],
        "cpio": cpio,
        "mtk_header": mtk_header,
        "page": page,
        "kernel_size": kernel_size,
        "ramdisk_size": ramdisk_size,
        "second_size": second_size,
    }


def iter_cpio(cpio):
    pos = 0
    while True:
        if cpio[pos:pos + 6] not in (b"070701", b"070702"):
            raise ValueError("invalid cpio entry at offset %d" % pos)
        header = cpio[pos:pos + 110]
        if len(header) != 110:
            raise ValueError("truncated cpio header")
        try:
            fields = []
            for i in range(13):
                field = header[6 + i * 8:6 + (i + 1) * 8]
                fields.append(0 if field == b"\0" * 8 else int(field, 16))
        except ValueError as exc:
            raise ValueError("invalid cpio numeric header") from exc
        namesize = fields[11]
        filesize = fields[6]
        if namesize < 1:
            raise ValueError("empty cpio name")
        name_start = pos + 110
        name_end = name_start + namesize
        if name_end > len(cpio) or cpio[name_end - 1] != 0:
            raise ValueError("unterminated cpio name")
        name = bytes(cpio[name_start:name_end - 1])
        data_start = align(name_end, 4)
        data_end = data_start + filesize
        if data_end > len(cpio):
            raise ValueError("truncated cpio file")
        yield {
            "name": name,
            "name_start": name_start,
            "name_len": namesize - 1,
            "data_start": data_start,
            "data_len": filesize,
            "data_end": data_end,
        }
        pos = align(data_end, 4)
        if name == b"TRAILER!!!":
            return


def _blank_wampy_preloads(data):
    result = bytearray()
    for line in data.splitlines(keepends=True):
        if line.endswith(b"\n"):
            body, ending = line[:-1], b"\n"
        else:
            body, ending = line, b""
        if (b"setenv LD_PRELOAD" in body and
                (b"libdmp_feature.so" in body or b"libsound_service_fw.so" in body)):
            body = b" " * len(body)
        result += body + ending
    return bytes(result)


def patch_initrd(cpio, init_remix):
    """Patch a full initrd in place. Return (bytes, changed_names)."""
    init_remix = bytes(init_remix)
    if not init_remix.endswith(b"\n"):
        init_remix += b"\n"
    entries = list(iter_cpio(cpio))
    by_name = {entry["name"]: entry for entry in entries}
    if b"init.rc" not in by_name:
        raise ValueError("initrd has no init.rc")
    if len(WAMPY_INITRC) != len(REMIX_INITRC):
        raise ValueError("init file names must have equal length")

    out = bytearray(cpio)
    changed = []
    initrc = by_name[b"init.rc"]
    content = bytes(out[initrc["data_start"]:initrc["data_end"]])
    if b"import init.wampy.rc" in content:
        if content.count(b"import init.wampy.rc") != 1:
            raise ValueError("ambiguous Wampy import in init.rc")
        content = content.replace(b"import init.wampy.rc", b"import init.remix.rc")
        out[initrc["data_start"]:initrc["data_end"]] = content
        changed.append("init.rc")
    elif b"import init.remix.rc" not in content:
        raise ValueError("init.rc has no recognized Remix/Wampy import")

    hagoromo = by_name.get(b"init.hagoromo.rc")
    if hagoromo:
        content = bytes(out[hagoromo["data_start"]:hagoromo["data_end"]])
        patched = _blank_wampy_preloads(content)
        if patched != content:
            out[hagoromo["data_start"]:hagoromo["data_end"]] = patched
            changed.append("init.hagoromo.rc")

    old = by_name.get(WAMPY_INITRC)
    if old is not None:
        if REMIX_INITRC in by_name:
            raise ValueError("initrd has both Wampy and Remix init files")
        if len(init_remix) > old["data_len"]:
            raise ValueError("Remix init file is larger than the Wampy init file")
        name_start = old["name_start"]
        out[name_start:name_start + old["name_len"]] = REMIX_INITRC
        out[old["data_start"]:old["data_end"]] = init_remix + b"\n" * (old["data_len"] - len(init_remix))
        changed.append("init.wampy.rc->init.remix.rc")
    elif REMIX_INITRC not in by_name:
        raise ValueError("initrd has neither Wampy nor Remix init file")

    if not changed:
        return bytes(out), changed
    return bytes(out), changed


def build_boot_image(original, cpio):
    parsed = parse_boot(original)
    gz = gzip.compress(cpio, compresslevel=9, mtime=0)
    if parsed["mtk_header"] is not None:
        header = bytearray(parsed["mtk_header"])
        struct.pack_into("<I", header, 4, len(gz))
        ramdisk = bytes(header) + gz
    else:
        ramdisk = gz
    boot_header = bytearray(parsed["header"])
    struct.pack_into("<I", boot_header, 16, len(ramdisk))
    page = parsed["page"]
    out = bytearray(boot_header)
    out += parsed["kernel"]
    out += b"\0" * (align(len(parsed["kernel"]), page) - len(parsed["kernel"]))
    out += ramdisk
    out += b"\0" * (align(len(ramdisk), page) - len(ramdisk))
    if parsed["second_size"]:
        out += parsed["second"]
        out += b"\0" * (align(len(parsed["second"]), page) - len(parsed["second"]))
    return bytes(out)


def check_remix(parsed):
    entries = {e["name"]: e for e in iter_cpio(parsed["cpio"])}
    if b"init.wampy.rc" in entries:
        raise ValueError("patched initrd still contains init.wampy.rc")
    if b"init.remix.rc" not in entries:
        raise ValueError("patched initrd has no init.remix.rc")
    content = parsed["cpio"][entries[b"init.rc"]["data_start"]:entries[b"init.rc"]["data_end"]]
    if b"import init.remix.rc" not in content:
        raise ValueError("patched init.rc does not import init.remix.rc")
    if b"init.wampy.rc" in content:
        raise ValueError("patched init.rc still references Wampy")
    if b"service adbd" not in content or b"start adbd" not in content:
        raise ValueError("patched init.rc no longer retains the standard adbd startup")
    if b"init.hagoromo.rc" in entries:
        h = parsed["cpio"][entries[b"init.hagoromo.rc"]["data_start"]:entries[b"init.hagoromo.rc"]["data_end"]]
        if b"libdmp_feature.so" in h or b"libsound_service_fw.so" in h:
            raise ValueError("patched init.hagoromo.rc still loads Wampy libraries")
    return True


def patch_boot_image(data, init_remix):
    parsed = parse_boot(data)
    cpio, changed = patch_initrd(parsed["cpio"], init_remix)
    if not changed:
        check_remix(parsed)
        return data
    out = build_boot_image(data, cpio)
    check_remix(parse_boot(out))
    return out


def main(argv=None):
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("boot", type=Path, help="current Wampy boot image")
    parser.add_argument("output", type=Path, help="new Remix-only boot image")
    parser.add_argument("--init-remix", type=Path,
                        default=root / "resources/boot/init.remix.rc")
    args = parser.parse_args(argv)
    original = args.boot.read_bytes()
    init_remix = args.init_remix.read_bytes()
    patched = patch_boot_image(original, init_remix)
    args.output.write_bytes(patched)
    parsed = parse_boot(patched)
    print(json.dumps({
        "input_sha256": hashlib.sha256(original).hexdigest(),
        "output_sha256": hashlib.sha256(patched).hexdigest(),
        "output_bytes": len(patched),
        "ramdisk_size": parsed["ramdisk_size"],
        "kernel_sha256": hashlib.sha256(parsed["kernel"]).hexdigest(),
    }, indent=2))


if __name__ == "__main__":
    main()
