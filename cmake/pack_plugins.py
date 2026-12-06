#!/usr/bin/env python3
"""Compress PixPeek lazy plugin DLLs into RCDATA blobs + embedded_plugins.rc."""
import os
import struct
import sys
import zlib

MAGIC = 0x4C445A50  # "PZDL" (little-endian)

PLUGIN_RES_IDS = {
    "pp_heif.dll": 5001,
    "pp_avif.dll": 5002,
    "pp_raw.dll":  5003,
    "pp_svg.dll":  5004,
    "pp_jp2.dll":  5005,
    "pp_jls.dll":  5006,
    "pp_jxl.dll":  5007,
    "pp_pdf.dll":  5008,
    "pp_ecw.dll":  5009,
}

def main():
    if len(sys.argv) < 3:
        print("Usage: pack_plugins.py <out_dir> <dll1> [dll2 ...]", file=sys.stderr)
        return 1

    out_dir = os.path.abspath(sys.argv[1])
    dll_paths = sys.argv[2:]
    os.makedirs(out_dir, exist_ok=True)

    rc_lines = [
        "#pragma code_page(65001)",
        "#include <windows.h>",
        "",
    ]

    total_raw = 0
    total_cmp = 0

    for dll in dll_paths:
        dll = os.path.abspath(dll)
        if not os.path.isfile(dll):
            print(f"Missing plugin DLL: {dll}", file=sys.stderr)
            return 2

        name = os.path.basename(dll)
        res_id = PLUGIN_RES_IDS.get(name.lower())
        if res_id is None:
            print(f"Unknown plugin resource ID for: {name}", file=sys.stderr)
            return 3
        zdll_path = os.path.join(out_dir, name + ".zdll")

        with open(dll, "rb") as f:
            raw = f.read()

        raw_size = len(raw)
        crc = zlib.crc32(raw) & 0xFFFFFFFF
        total_raw += raw_size

        # Reuse existing .zdll if header (magic, origSize, crc32) already matches
        need_write = True
        if os.path.isfile(zdll_path):
            try:
                with open(zdll_path, "rb") as f:
                    hdr = f.read(12)
                if len(hdr) == 12:
                    m, sz, c = struct.unpack("<III", hdr)
                    if m == MAGIC and sz == raw_size and c == crc:
                        need_write = False
            except OSError:
                pass

        if need_write:
            comp = zlib.compress(raw, level=9)
            blob = struct.pack("<III", MAGIC, raw_size, crc) + comp
            with open(zdll_path, "wb") as f:
                f.write(blob)
            total_cmp += len(blob)
        else:
            total_cmp += os.path.getsize(zdll_path)

        rc_path = zdll_path.replace("\\", "/")
        rc_lines.append(f'{res_id} RCDATA "{rc_path}"')

    rc_text = "\n".join(rc_lines) + "\n"
    rc_out = os.path.join(out_dir, "embedded_plugins.rc")
    old_rc = ""
    if os.path.isfile(rc_out):
        with open(rc_out, "r", encoding="utf-8") as f:
            old_rc = f.read()
    if old_rc != rc_text:
        with open(rc_out, "w", encoding="utf-8") as f:
            f.write(rc_text)

    print(
        f"Embedded {len(dll_paths)} plugins: "
        f"{total_raw / (1024*1024):.2f} MB -> {total_cmp / (1024*1024):.2f} MB (zlib-9)"
    )
    return 0

if __name__ == "__main__":
    sys.exit(main())
