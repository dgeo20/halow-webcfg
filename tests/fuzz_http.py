#!/usr/bin/env python3
"""Throws malformed / random HTTP requests at the node, then checks it is alive."""
import base64, random, socket, sys, urllib.request
H = sys.argv[1] if len(sys.argv) > 1 else "10.99.0.2"
random.seed(7)
tok = base64.b64encode(b"admin:admin")
parts = [b"GET", b"POST", b"PUT", b" ", b"/", b"/api/", b"/api/radio", b"/api/status", b"HTTP/1.1", b"\r\n",
         b"\r\n\r\n", b"Authorization: Basic " + tok, b"Authorization: Basic !!!", b"Content-Length: ",
         b"999999", b"-5", b"12", b"X-Webcfg: 1", b"{", b"}", b'"ssid":', b"\x00", b"\xff" * 5, b":" * 40]
sent = 0
for i in range(1500):
    payload = b"".join(random.choice(parts) for _ in range(random.randint(1, 25)))
    if random.random() < 0.3:
        payload = b"POST /api/radio HTTP/1.1\r\nAuthorization: Basic " + tok + b"\r\nX-Webcfg: 1\r\nContent-Length: " + \
                  str(random.randint(0, 300)).encode() + b"\r\n\r\n" + bytes(random.getrandbits(8) for _ in range(random.randint(0, 200)))
    try:
        s = socket.create_connection((H, 80), timeout=2)
        s.sendall(payload)
        if random.random() < 0.5:
            s.shutdown(socket.SHUT_WR)
        try:
            s.recv(4096)
        except socket.timeout:
            pass
        s.close()
        sent += 1
    except OSError:
        pass
r = urllib.request.Request(f"http://{H}/api/status")
r.add_header("Authorization", "Basic " + tok.decode())
print("sent", sent, "-> still alive:", urllib.request.urlopen(r, timeout=5).status == 200)
