#!/usr/bin/env python3
"""
End-to-end API tests against a running node (hostsim on a TAP, or a real
bridge). Usage:  python3 api_test.py 10.99.0.2 [password]
"""
import base64
import json
import socket
import sys
import threading
import time
import urllib.error
import urllib.request

HOST = sys.argv[1] if len(sys.argv) > 1 else "10.99.0.2"
PW = sys.argv[2] if len(sys.argv) > 2 else "admin"
fails = 0


def check(cond, msg):
    global fails
    print(("  ok   " if cond else "  FAIL ") + msg)
    if not cond:
        fails += 1


def req(method, path, body=None, pw=None, xhdr=True, host=None, raw_body=None):
    url = f"http://{host or HOST}{path}"
    data = None
    if raw_body is not None:
        data = raw_body
    elif body is not None:
        data = json.dumps(body).encode()
    r = urllib.request.Request(url, data=data, method=method)
    tok = base64.b64encode(f"admin:{pw or PW}".encode()).decode()
    r.add_header("Authorization", "Basic " + tok)
    if xhdr and method == "POST":
        r.add_header("X-Webcfg", "1")
    if data is not None:
        r.add_header("Content-Type", "application/json")
    try:
        with urllib.request.urlopen(r, timeout=5) as resp:
            return resp.status, resp.read(), dict(resp.headers)
    except urllib.error.HTTPError as e:
        return e.code, e.read(), dict(e.headers)


def j(b):
    return json.loads(b.decode())


def raw(payload, timeout=5):
    s = socket.create_connection((HOST, 80), timeout=timeout)
    s.sendall(payload)
    out = b""
    try:
        while True:
            d = s.recv(4096)
            if not d:
                break
            out += d
    except socket.timeout:
        out += b"<timeout>"
    s.close()
    return out


print("== auth & routing")
st, body, h = req("GET", "/api/status", pw="wrong")
check(st == 401 and "WWW-Authenticate" in h, "wrong password -> 401 + WWW-Authenticate")
st, body, h = req("GET", "/")
check(st == 200 and h.get("Content-Encoding") == "gzip", "GET / -> gzip page")
check(h.get("X-Frame-Options") == "DENY", "anti-clickjacking header")
st, body, _ = req("GET", "/nope")
check(st == 404, "unknown path -> 404")
st, body, _ = req("GET", "/api/nope")
check(st == 404, "unknown api -> 404")
st, body, _ = req("POST", "/api/reboot", {}, xhdr=False)
check(st == 403, "POST without X-Webcfg -> 403 (CSRF guard)")

print("== status / config")
st, body, _ = req("GET", "/api/status")
s = j(body)
check(st == 200 and s["node"]["pw_default"] is True, "status ok, default password flagged")
check(len(s["stations"]) == 2 and -60 <= s["stations"][0]["rssi"] <= -55, "stations listed")
st, body, _ = req("GET", "/api/config")
c = j(body)
check(st == 200 and c["radio"]["ssid"] == "hgic_ah_test", "config radio ssid")
check(len(c["radio"]["key"]) == 64, "key exported as 64 hex")
check(c["radio"]["chan_list"] == [8660], "chan_list")

print("== radio validation")
cases = [
    ({"bss_bw": 3}, "bss_bw"),
    ({"chan_list": [7000]}, "chan_list"),
    ({"chan_list": []}, "chan_list"),
    ({"chan_list": list(range(8630, 8630 + 17))}, "chan_list"),
    ({"tx_power": 30}, "tx_power"),
    ({"tx_mcs": 9}, "tx_mcs"),
    ({"key": "zz"}, "key"),
    ({"key": "00" * 31}, "key"),
    ({"ssid": ""}, "ssid"),
    ({"ssid": "x" * 33}, "ssid"),
    ({"role": 7}, "role"),
    ({"country": "E1"}, "country"),
    ({"freq_start": 8650, "freq_end": 8640}, "freq_start"),
    ({"encrypt": "yes"}, "encrypt"),
]
for payload, field in cases:
    st, body, _ = req("POST", "/api/radio", payload)
    r = j(body)
    check(st == 400 and r.get("field") == field, f"reject {payload!s:.50} ({r.get('err')})")
st, body, _ = req("POST", "/api/radio", raw_body=b"{not json")
check(st == 400, "invalid JSON -> 400")

print("== radio update")
newkey = "ab" * 32
st, body, _ = req("POST", "/api/radio", {
    "role": 0, "ssid": "CCPB-HaLow", "encrypt": True, "key": newkey,
    "chan_list": [8640, 8660], "bss_bw": 2, "tx_power": 14, "tx_mcs": 255,
    "beacon_int": 500, "dtim": 2, "country": "eu", "ap_hide": True, "apply": False})
check(st == 200 and j(body)["ok"], "valid radio update accepted")
st, body, _ = req("GET", "/api/config")
c = j(body)["radio"]
check(c["ssid"] == "CCPB-HaLow" and c["key"] == newkey and c["chan_list"] == [8640, 8660]
      and c["country"] == "EU" and c["ap_hide"] is True and c["role"] == 0, "radio settings persisted")
st, body, _ = req("POST", "/api/radio", {"ssid": "Réseau ✓"})
st2, body2, _ = req("GET", "/api/config")
check(st == 200 and j(body2)["radio"]["ssid"] == "Réseau ✓", "UTF-8 SSID round trip")

print("== keygen / pair / nodes")
st, body, _ = req("POST", "/api/keygen", {"phrase": "correct horse battery"})
import hashlib
check(st == 200 and j(body)["key"] == hashlib.sha256(b"correct horse battery").hexdigest(), "keygen = SHA-256(phrase)")
st, body, _ = req("POST", "/api/keygen", {"phrase": "short"})
check(st == 400, "keygen rejects short phrase")
st, body, _ = req("POST", "/api/pair", {"start": True})
check(st == 200, "pairing start")
st, body, _ = req("POST", "/api/nodes", {})
check(st == 200, "discovery refresh")
st, body, _ = req("GET", "/api/nodes")
n = j(body)["nodes"]
check(st == 200 and n[0]["self"] is True and n[0]["name"].startswith("halow-"), "nodes list has self")

print("== network validation")
for payload, field in [({"ip_mode": "auto"}, "ip_mode"), ({"ip": "1.2.3"}, "ip"),
                       ({"mask": "255.0.255.0"}, "mask"), ({"name": "bad name"}, "name"),
                       ({"fb_ip": "0.1.2.3"}, "fb_ip"), ({"name": "x" * 30}, "name")]:
    st, body, _ = req("POST", "/api/network", payload)
    check(st == 400 and j(body).get("field") == field, f"reject network {payload}")
st, body, _ = req("POST", "/api/network", {"name": "relais-nord", "fb_ip": "192.168.200.77"})
check(st == 200, "network name/fallback update")
st, body, _ = req("GET", "/api/config")
check(j(body)["network"]["name"] == "relais-nord", "name persisted")

print("== robustness")
r = raw(b"GARBAGE\r\n\r\n")
check(r.startswith(b"HTTP/1.1 400") or r.startswith(b"HTTP/1.1 401"), "garbage request handled")
r = raw(b"GET / HTTP/1.1\r\nX: " + b"a" * 3000 + b"\r\n\r\n")
check(r.startswith(b"HTTP/1.1 413"), "oversized request -> 413")
tok = base64.b64encode(f"admin:{PW}".encode())
big = b'{"phrase":"' + b"a" * 1800 + b'"}'
r = raw(b"POST /api/keygen HTTP/1.1\r\nAuthorization: Basic " + tok +
        b"\r\nX-Webcfg: 1\r\nContent-Length: " + str(len(big)).encode() + b"\r\n\r\n" + big)
check(r.startswith(b"HTTP/1.1 413"), "body over limit -> 413")
# body split across TCP segments
s = socket.create_connection((HOST, 80), timeout=5)
body = b'{"phrase":"split body phrase"}'
s.sendall(b"POST /api/keygen HTTP/1.1\r\nAuthorization: Basic " + tok +
          b"\r\nX-Webcfg: 1\r\nContent-Length: " + str(len(body)).encode() + b"\r\n\r\n")
time.sleep(0.3)
s.sendall(body[:10]); time.sleep(0.3); s.sendall(body[10:])
out = b""
while True:
    d = s.recv(4096)
    if not d:
        break
    out += d
s.close()
check(out.startswith(b"HTTP/1.1 200") and hashlib.sha256(b"split body phrase").hexdigest().encode() in out,
      "request split in several TCP segments")

# parallel load: more clients than connection slots
results = []
def worker():
    for _ in range(10):
        try:
            st, b, _ = req("GET", "/api/status")
            results.append(st)
        except Exception as e:
            results.append(str(e))
ths = [threading.Thread(target=worker) for _ in range(6)]
[t.start() for t in ths]; [t.join() for t in ths]
okc = sum(1 for x in results if x == 200)
check(okc >= 40, f"parallel clients: {okc}/60 answered 200 (rest refused cleanly)")
st, body, _ = req("GET", "/api/status")
check(st == 200, "server still healthy after load")

# idle connection is dropped (slowloris)
s = socket.create_connection((HOST, 80), timeout=30)
s.sendall(b"GET / HTTP/1.1\r\n")
t0 = time.time()
try:
    d = s.recv(10)
except Exception:
    d = b"exc"
check(time.time() - t0 < 25, f"idle connection closed after {time.time()-t0:.1f}s")
s.close()

print("== password")
st, body, _ = req("POST", "/api/password", {"old": "nope", "new": "secret123"})
check(st == 403, "wrong old password rejected")
st, body, _ = req("POST", "/api/password", {"old": PW, "new": "123"})
check(st == 400, "too short new password rejected")
st, body, _ = req("POST", "/api/password", {"old": PW, "new": "Secret-123"})
check(st == 200, "password changed")
st, _, _ = req("GET", "/api/status", pw=PW)
check(st == 401, "old password no longer accepted")
st, body, _ = req("GET", "/api/status", pw="Secret-123")
check(st == 200 and j(body)["node"]["pw_default"] is False, "new password works")
st, body, _ = req("POST", "/api/password", {"old": "Secret-123", "new": PW}, pw="Secret-123")
check(st == 400 or st == 200, "restore password (len check)")

print("== brute-force brake")
for _ in range(9):
    req("GET", "/api/status", pw="bad")
st, _, _ = req("GET", "/api/status", pw="bad")
check(st == 429, "too many failures -> 429")

print()
print("API TESTS", "OK" if fails == 0 else f"FAILED ({fails})")
sys.exit(1 if fails else 0)
