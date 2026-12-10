#!/usr/bin/env python3
"""
mem_check.py - after linking, show how much RAM is left for the bridge
packet pool (SKB pool) and fail the build if it becomes dangerously small.

The whole firmware runs from SRAM. At boot the area [__heap_start, __heap_end)
is split (project/sys_config.h) into:
  TDMA buffer (12800) + system heap (50K + 1K * WNB_STA_COUNT)
  + radio RX buffer (WIFI_RX_BUFF_SIZE) + SKB pool (everything left).

    python3 mem_check.py <nm> <elf> <rxbuf>
"""
import subprocess
import sys

STOCK_HEAP_START = 0x20059BF8          # official hgSDK-v1.6.4.3-38054-wnb image
TDMA = 32 * 4 * 100
SYS_HEAP = 50 * 1024 + 1024 * 8        # WNB_STA_COUNT = 8
STOCK_RXBUF = 128 * 1024 - 1024 * 8
MIN_SKB = 48 * 1024                    # refuse below this
WARN_SKB = 72 * 1024


def main() -> int:
    nm, elf, rxbuf = sys.argv[1], sys.argv[2], int(sys.argv[3], 0)
    syms = {}
    for line in subprocess.run([nm, elf], capture_output=True, text=True, check=True).stdout.splitlines():
        parts = line.split()
        if len(parts) == 3:
            syms[parts[2]] = int(parts[0], 16)
    start, end = syms.get("__heap_start"), syms.get("__heap_end")
    if start is None or end is None:
        print("mem_check: __heap_start/__heap_end not found, skipping")
        return 0
    pool = end - start
    skb = pool - TDMA - SYS_HEAP - rxbuf
    stock_skb = (end - STOCK_HEAP_START) - TDMA - SYS_HEAP - STOCK_RXBUF
    print("---- RAM budget --------------------------------------------")
    print(f" code+data+bss grew by   {start - STOCK_HEAP_START:7d} B vs stock firmware")
    print(f" radio RX buffer         {rxbuf:7d} B (stock {STOCK_RXBUF})")
    print(f" bridge SKB pool         {skb:7d} B (stock {stock_skb})")
    print("------------------------------------------------------------")
    if skb < MIN_SKB:
        print(f"ERROR: SKB pool below {MIN_SKB} B - the bridge would run out of buffers.")
        return 1
    if skb < WARN_SKB:
        print("WARNING: SKB pool is small; heavy traffic may see more drops.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
