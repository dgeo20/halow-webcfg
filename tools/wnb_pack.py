#!/usr/bin/env python3
"""
wnb_pack.py - packs a raw TXW8301 (TXW4002A) WNB firmware binary into a
flashable image, identical in layout to what Taixin's makecode.exe produces.

Layout of the output image:
  0x0000  BOOT header (0x20 bytes, CRC16/MODBUS self-check)
  0x0020  SPI INFO header (copied from the template image)
  0x....  FW INFO header (copied, param CRC16 recomputed)
  ......  template bytes up to the code offset (copied verbatim)
  0x2000  code = raw binary
               + param block written at code offset 0x100 (u16 total size + data)
               + 128-byte trailer: 124 x 0x00 + CRC32 (LE)
          The trailer CRC is chosen so that the reflected CRC-32 of the whole
          code region (trailer included) equals 0xFFFFFFFF.

The header region is taken from an official image (--template), so chip id,
SPI flash timings and boot options stay exactly those of the stock firmware.

Self-test:  python3 wnb_pack.py --selftest RAW.bin OFFICIAL.bin
            rebuilds OFFICIAL.bin from RAW.bin and checks it is byte-identical.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

CODE_OFF_DEFAULT = 0x2000
PARAM_OFF_IN_CODE = 0x100
TRAILER_LEN = 128


def crc32_reg(data: bytes) -> int:
    """Reflected CRC-32 (poly 0xEDB88320, init 0xFFFFFFFF), NO final xor."""
    crc = 0xFFFFFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xEDB88320 if crc & 1 else crc >> 1
    return crc & 0xFFFFFFFF


def crc16_modbus(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc & 0xFFFF


BOOT_FMT = "<HBBIIIIHHHHHH"  # 0x20 bytes


def parse_template(tpl: bytes) -> dict:
    if len(tpl) < 0x200 or tpl[:2] != b"\x69\x5A":
        raise SystemExit("template: not a TXW boot image (bad flag)")
    if crc16_modbus(tpl[:0x20]) != 0:
        raise SystemExit("template: boot header CRC invalid")
    boot = list(struct.unpack(BOOT_FMT, tpl[:0x20]))
    code_off = boot[5]
    spi_off = 0x20
    if tpl[spi_off] != 0x01:
        raise SystemExit("template: SPI info header missing")
    spi_total = tpl[spi_off + 1] + 2
    if crc16_modbus(tpl[spi_off:spi_off + spi_total]) != 0:
        raise SystemExit("template: SPI info CRC invalid")
    fw_off = spi_off + spi_total
    if tpl[fw_off] != 0x02:
        raise SystemExit("template: FW info header missing")
    fw_total = tpl[fw_off + 1] + 2
    if fw_total != 25 or crc16_modbus(tpl[fw_off:fw_off + fw_total]) != 0:
        raise SystemExit("template: FW info header invalid")
    tcode = tpl[code_off:]
    plen = struct.unpack_from("<H", tcode, PARAM_OFF_IN_CODE)[0]
    # u16 at 0x100 is the TOTAL param block size (length field included),
    # e.g. param.bin = "04 00 2B 1A".
    param = tcode[PARAM_OFF_IN_CODE:PARAM_OFF_IN_CODE + plen]
    return {"boot": boot, "code_off": code_off, "fw_off": fw_off,
            "fw_total": fw_total, "param": param}


def pack(raw: bytes, tpl: bytes, param: bytes | None = None) -> bytes:
    t = parse_template(tpl)
    code_off = t["code_off"]
    param = t["param"] if param is None else param

    code = bytearray(raw)
    if len(code) < PARAM_OFF_IN_CODE + len(param):
        raise SystemExit("raw binary too small")
    # The firmware reserves the param area: u16 length at 0x100 must match.
    want_len = struct.unpack_from("<H", code, PARAM_OFF_IN_CODE)[0]
    if want_len not in (0, len(param)):
        raise SystemExit(f"param area length mismatch: code says {want_len}, "
                         f"param has {len(param)}")
    code[PARAM_OFF_IN_CODE:PARAM_OFF_IN_CODE + len(param)] = param

    body = bytes(code) + b"\x00" * (TRAILER_LEN - 4)
    trailer_crc = crc32_reg(body)
    code = body + struct.pack("<I", trailer_crc)
    assert crc32_reg(code) == 0  # == 0xFFFFFFFF after final xor

    out = bytearray(tpl[:code_off])

    boot = list(t["boot"])
    boot[6] = len(code)                 # boot_from_flash_len
    boot[7] = crc16_modbus(code)        # boot_data_crc
    boot[12] = 0
    hdr = struct.pack(BOOT_FMT, *boot)
    hdr = hdr[:-2] + struct.pack("<H", crc16_modbus(hdr[:-2]))
    out[0:0x20] = hdr

    fw_off, fw_total = t["fw_off"], t["fw_total"]
    fw = bytearray(out[fw_off:fw_off + fw_total])
    # FW info: <BBIIIHBIH + crc16 ; code_crc32 stays 0 like factory images,
    # param_crc16 = CRC16 of the param block (len + data).
    struct.pack_into("<H", fw, 21, crc16_modbus(param))
    struct.pack_into("<H", fw, 23, crc16_modbus(bytes(fw[:23])))
    out[fw_off:fw_off + fw_total] = fw

    out += code
    return bytes(out)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("raw", help="raw binary from objcopy -O binary")
    ap.add_argument("--template", required=False,
                    help="official Taixin WNB image used for the header region")
    ap.add_argument("-o", "--output", help="output image")
    ap.add_argument("--selftest", metavar="OFFICIAL",
                    help="rebuild OFFICIAL from RAW and compare byte-for-byte")
    a = ap.parse_args()

    raw = Path(a.raw).read_bytes()
    if a.selftest:
        off = Path(a.selftest).read_bytes()
        got = pack(raw, off)
        if got == off:
            print(f"SELFTEST OK: {len(got)} bytes, identical to {a.selftest}")
            return 0
        diff = [i for i in range(min(len(got), len(off))) if got[i] != off[i]]
        print(f"SELFTEST FAIL: len {len(got)} vs {len(off)}, "
              f"{len(diff)} differing bytes, first at {[hex(x) for x in diff[:8]]}")
        return 1

    if not a.template or not a.output:
        ap.error("--template and -o are required")
    img = pack(raw, Path(a.template).read_bytes())
    Path(a.output).write_bytes(img)
    print(f"packed {a.raw} ({len(raw)} B) -> {a.output} ({len(img)} B)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
