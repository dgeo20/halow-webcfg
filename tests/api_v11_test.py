#!/usr/bin/env python3
"""v1.1 endpoints: align, history, scan, noise, stations, multicast, group push.
Needs two hostsim nodes: A=10.99.0.2 (TAP) and B=10.99.0.3 (over simulated air)."""
import base64, json, sys, time, urllib.error, urllib.request
A, B = "10.99.0.2", "10.99.0.3"
fails = 0
def check(c, m):
    global fails
    print(("  ok   " if c else "  FAIL ") + m)
    fails += 0 if c else 1
def req(method, host, path, body=None, pw="admin"):
    r = urllib.request.Request(f"http://{host}{path}", data=None if body is None else json.dumps(body).encode(), method=method)
    r.add_header("Authorization", "Basic " + base64.b64encode(f"admin:{pw}".encode()).decode())
    if method == "POST": r.add_header("X-Webcfg", "1")
    try:
        with urllib.request.urlopen(r, timeout=6) as x: return x.status, json.loads(x.read() or b"{}")
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read() or b"{}")

st, a = req("GET", A, "/api/align")
check(st == 200 and len(a["links"]) == 2 and "rssi" in a["links"][0], "align: links with rssi")
st, s = req("GET", A, "/api/status")
check(st == 200 and "temp" in s and 40 <= s["temp"] <= 44, f"status temperature {s.get('temp')}")
check(s["radio"]["connected"] is True, "status connected flag")
u0 = [x.get("uptime_s") for x in s["stations"]]
time.sleep(2.2)
_, s2 = req("GET", A, "/api/status")
u1 = [x.get("uptime_s") for x in s2["stations"]]
check(all(isinstance(v, int) for v in u0 + u1) and all(b >= a + 1 for a, b in zip(u0, u1)), f"station connection time {u0} -> {u1}")
time.sleep(6)
st, h = req("GET", A, "/api/history")
raw = base64.b64decode(h["data"])
check(st == 200 and h["count"] >= 2 and len(raw) == 7 * h["count"], f"history: {h['count']} samples, {len(raw)} bytes")
r0 = raw[-7] - 256 if raw[-7] > 127 else raw[-7]
check(-80 < r0 < -40 and (raw[-4] | raw[-3] << 8) > 0, f"history last sample rssi={r0} tx/s={raw[-4] | raw[-3] << 8}")
st, r = req("POST", A, "/api/scan", {})
check(st == 409, "scan refused in AP role")
st, _ = req("POST", A, "/api/radio", {"role": 0, "apply": False})
st, r = req("POST", A, "/api/scan", {})
check(st == 200, "scan accepted in station role")
st, r = req("GET", A, "/api/scan")
check(st == 200 and len(r["bss"]) == 3 and r["bss"][0]["ssid"] == "CCPB-HaLow", "scan results")
req("POST", A, "/api/radio", {"role": 1, "apply": False})
st, r = req("GET", A, "/api/noise")
check(st == 200 and len(r["chans"]) == 4 and r["chans"][0]["freq"] == 8640, "noise per channel")
st, r = req("POST", A, "/api/noise", {})
check(st == 200, "noise measurement start")
st, r = req("POST", A, "/api/sta", {"mac": "00:1C:C2:AA:BB:11", "action": "unpair"})
check(st == 200, "unpair station")
st, r = req("POST", A, "/api/sta", {"mac": "00:1C:C2:AA:BB:99", "action": "disconnect"})
check(st == 404, "disconnect unknown station -> 404")
st, r = req("POST", A, "/api/sta", {"mac": "zz", "action": "unpair"})
check(st == 400, "bad MAC -> 400")
st, c = req("GET", A, "/api/config")
check(c["radio"]["mcast_mcs"] == 255 and c["radio"]["mcast_to_ucast"] is True and len(c["radio"]["paired"]) == 2, "config multicast + paired list")
st, r = req("POST", A, "/api/radio", {"mcast_mcs": 1, "mcast_bw": 2, "mcast_dup": 2, "mcast_clearch": True, "mcast_to_ucast": False, "only_paired": True, "apply": False})
st2, c = req("GET", A, "/api/config")
cr = c["radio"]
check(st == 200 and cr["mcast_mcs"] == 1 and cr["mcast_bw"] == 2 and cr["mcast_dup"] == 2 and cr["mcast_clearch"] and not cr["mcast_to_ucast"] and cr["only_paired"], "multicast settings saved")
check(s["stations"][0].get("tx_mcs") == 7 and s["stations"][0].get("snr") == 31 and s["radio"].get("agg_now") == 8, "station MCS / SNR and aggregation in status")
st, _ = req("POST", A, "/api/radio", {"agg_cnt": 16, "apply": False})
_, c = req("GET", A, "/api/config")
check(st == 200 and c["radio"]["agg_cnt"] == 16, "aggregation saved")
st, r = req("POST", A, "/api/radio", {"agg_cnt": 65})
check(st == 400 and r.get("field") == "agg_cnt", "aggregation out of range refused")
req("POST", A, "/api/radio", {"agg_cnt": 0, "apply": False})
st, _ = req("POST", A, "/api/radio", {"ack_tmo": 55, "apply": False})
_, c = req("GET", A, "/api/config")
check(st == 200 and c["radio"]["ack_tmo"] == 55, "extra ACK timeout saved")
for bad, f in [({"ack_tmo": 1001}, "ack_tmo"), ({"mcast_bw": 3}, "mcast_bw"), ({"mcast_dup": 9}, "mcast_dup"), ({"mcast_mcs": 8}, "mcast_mcs")]:
    st, r = req("POST", A, "/api/radio", bad)
    check(st == 400 and r.get("field") == f, f"reject {bad}")

st, _ = req("POST", A, "/api/system", {"key_mode": 1})
_, c = req("GET", A, "/api/config")
check(st == 200 and c["system"]["key_mode"] == 1, "pair button: reset only")
st, r = req("POST", A, "/api/system", {"key_mode": 3})
check(st == 400 and r.get("field") == "key_mode", "pair button: invalid mode refused")
req("POST", A, "/api/system", {"key_mode": 0})
print("== group push A -> B over simulated radio")
st, n = req("GET", A, "/api/nodes")
check(any(x["ip"] == B for x in n["nodes"]), "B discovered by A")
st, r = req("POST", A, "/api/group", {"targets": ["10.99.0.77"], "radio": {"ssid": "x"}})
check(st == 400 and r.get("field") == "targets", "unknown target refused (no SSRF)")
radio = {"ssid": "GROUPE-TEST", "encrypt": True, "key": "cd" * 32, "chan_list": [8650], "bss_bw": 2, "tx_power": 12, "ack_tmo": 35, "apply": False}
st, r = req("POST", A, "/api/group", {"targets": [B], "radio": radio})
check(st == 200, "group push started")
for _ in range(20):
    time.sleep(0.3)
    st, g = req("GET", A, "/api/group")
    if not g["busy"]: break
check(g["results"][0]["code"] == 200, f"group result for B: {g['results']}")
st, cb = req("GET", B, "/api/config")
check(cb["radio"]["ssid"] == "GROUPE-TEST" and cb["radio"]["key"] == "cd" * 32 and cb["radio"]["chan_list"] == [8650] and cb["radio"]["tx_power"] == 12 and cb["radio"]["ack_tmo"] == 35, "B received the settings")
# different password on B -> 401 reported
st, _ = req("POST", B, "/api/password", {"old": "admin", "new": "autre-mdp"})
st, r = req("POST", A, "/api/group", {"targets": [B], "radio": radio})
for _ in range(20):
    time.sleep(0.3)
    st, g = req("GET", A, "/api/group")
    if not g["busy"]: break
check(g["results"][0]["code"] == 401, "different password reported as 401")
print("V1.1 TESTS", "OK" if not fails else f"FAILED ({fails})")
sys.exit(1 if fails else 0)
