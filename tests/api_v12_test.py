#!/usr/bin/env python3
"""v1.2: ping, traceroute, DNS. Needs hostsim A (10.99.0.2, TAP), B (10.99.0.3 over
simulated air) and tests/dnsd.py on 10.99.0.1:53. The host (10.99.0.1) must have
ip_forward=1 so that it answers TTL-exceeded for hop 1 of the traceroute."""
import base64, json, sys, time, urllib.error, urllib.request
fails = 0
def check(c, m):
    global fails
    print(("  ok   " if c else "  FAIL ") + m); fails += 0 if c else 1
def rq(m, p, b=None, h="10.99.0.2"):
    r = urllib.request.Request(f"http://{h}{p}", data=None if b is None else json.dumps(b).encode(), method=m)
    r.add_header("Authorization", "Basic " + base64.b64encode(b"admin:admin").decode()); r.add_header("X-Webcfg", "1")
    try:
        with urllib.request.urlopen(r, timeout=5) as x: return x.status, json.loads(x.read())
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read())
def run(b, wait=40):
    st, _ = rq("POST", "/api/diag", b)
    d = {}
    for _ in range(wait * 4):
        time.sleep(.25); _, d = rq("GET", "/api/diag")
        if d["state"] in ("done", "error"): break
    return st, d
st, _ = rq("POST", "/api/network", {"ip_mode": "static", "ip": "10.99.0.2", "mask": "255.255.255.0", "gw": "10.99.0.1", "dns": "10.99.0.1"})
check(st == 200, "static addressing with gateway and DNS")
time.sleep(3)
_, s = rq("GET", "/api/status"); check(s["net"]["dns"] == "10.99.0.1", "DNS server in status")
_, c = rq("GET", "/api/config"); check(c["network"]["dns"] == "10.99.0.1", "DNS server saved")
st, d = run({"type": "ping", "host": "10.99.0.1", "count": 3, "interval": 300})
check(d["state"] == "done" and d["recv"] == 3 and [x["n"] for x in d["res"]] == [1, 2, 3], "ping host over cable")
st, d = run({"type": "ping", "host": "10.99.0.3", "count": 2, "size": 1400, "interval": 300})
check(d["recv"] == 2, "ping 1400 bytes over the simulated radio")
st, d = run({"type": "ping", "host": "pont-b.lan", "count": 2, "interval": 300})
check(d["ip"] == "10.99.0.3" and d["recv"] == 2, "ping by name (DNS, CNAME skipped)")
st, d = run({"type": "ping", "host": "inconnu.lan"})
check(d["state"] == "error" and d["err"] == "unknown host", "unknown name")
st, d = run({"type": "ping", "host": "10.99.0.99", "count": 2, "interval": 300})
check(d["recv"] == 0 and all(x["ms"] == -1 for x in d["res"]), "timeouts reported")
st, d = run({"type": "trace", "host": "203.0.113.9", "count": 3})
check(d["res"][0]["ip"] == "10.99.0.1" and not d["res"][0].get("end"), "traceroute hop 1 = gateway (TTL exceeded)")
st, d = run({"type": "trace", "host": "10.99.0.3"})
check(len(d["res"]) == 1 and d["res"][0].get("end"), "traceroute to a direct neighbour ends at hop 1")
for b, f in [({"type": "ping", "host": "a b"}, "host"), ({"type": "ping", "host": "x", "size": 5000}, "size"),
             ({"type": "ping", "host": "x", "count": 0}, "count"), ({"type": "trace", "host": "x", "count": 31}, "count"),
             ({"type": "ping", "host": ".."}, "host"), ({"type": "boom", "host": "x"}, "type")]:
    st, r = rq("POST", "/api/diag", b); check(st == 400 and r.get("field") == f, f"reject {b}")
rq("POST", "/api/diag", {"type": "ping", "host": "10.99.0.1", "count": 50})
st, _ = rq("POST", "/api/diag", {"type": "ping", "host": "10.99.0.1"}); check(st == 409, "one test at a time")
rq("POST", "/api/diag", {"type": "stop"}); time.sleep(.4)
_, d = rq("GET", "/api/diag"); check(d["state"] == "done" and d["err"] == "stopped", "stop")
st, d = run({"type": "ping", "host": "10.99.0.1", "count": 40, "interval": 200}, 30)
_, raw = rq("GET", "/api/diag")
check(len(d["res"]) == 30 and d["res"][-1]["n"] == 40, "only the last 30 lines are kept")
print("V1.2 TESTS", "OK" if not fails else f"FAILED ({fails})"); sys.exit(1 if fails else 0)
