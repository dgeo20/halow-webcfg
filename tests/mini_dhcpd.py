#!/usr/bin/env python3
"""Tiny DHCP server bound to tapw0 for the host test bench (offers 10.99.0.50)."""
import socket, struct, sys
IFACE, SERVER, OFFER = b"tapw0", "10.99.0.1", "10.99.0.50"
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
s.setsockopt(socket.SOL_SOCKET, 25, IFACE)          # SO_BINDTODEVICE
s.bind(("0.0.0.0", 67))
def opt(code, data): return bytes([code, len(data)]) + data
while True:
    pkt, _ = s.recvfrom(2048)
    if len(pkt) < 240 or pkt[0] != 1: continue
    xid, chaddr = pkt[4:8], pkt[28:44]
    opts, i, mtype, host = pkt[240:], 0, 0, b""
    while i < len(opts) and opts[i] != 255:
        if opts[i] == 0: i += 1; continue
        c, l = opts[i], opts[i+1]; v = opts[i+2:i+2+l]
        if c == 53: mtype = v[0]
        if c == 12: host = v
        i += 2 + l
    reply = {1: 2, 3: 5}.get(mtype)
    if not reply: continue
    print(f"dhcp: {'DISCOVER' if mtype==1 else 'REQUEST'} from {chaddr[:6].hex(':')} host={host.decode(errors='replace')}", flush=True)
    hdr = struct.pack("!BBBB4sHH4s4s4s4s16s64s128s", 2, 1, 6, 0, xid, 0, 0x8000, b"\0"*4,
                      socket.inet_aton(OFFER), socket.inet_aton(SERVER), b"\0"*4, chaddr, b"", b"")
    o = b"\x63\x82\x53\x63" + opt(53, bytes([reply])) + opt(54, socket.inet_aton(SERVER)) + \
        opt(51, struct.pack("!I", 3600)) + opt(1, socket.inet_aton("255.255.255.0")) + \
        opt(3, socket.inet_aton(SERVER)) + b"\xff"
    s.sendto(hdr + o, ("255.255.255.255", 68))
