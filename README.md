# HaLow WebCfg

**A standalone web interface for Wi‑Fi HaLow (802.11ah) Ethernet bridges based on the Taixin TXW8301.**

🇬🇧 English · [🇫🇷 Français](README.fr.md)

Low‑cost HaLow Ethernet bridges built on the Taixin TXW8301 (Anjielo and similar boxes)
ship with a firmware that can only be configured through AT commands or a pairing button.
HaLow WebCfg keeps **Taixin's original radio stack unchanged** and adds, **on every node**,
a web interface in the style of a Wi‑Fi access point: no server, no app, no cloud.

![Dashboard](docs/images/dashboard-en.png)

| Tools: ping, traceroute, survey, noise | Radio settings |
|---|---|
| ![Tools](docs/images/tools-en.png) | ![Radio](docs/images/radio-en.png) |

> Screenshots of version 1.2.6 on the Linux test bench (simulated radio, realistic values).
> The interface switches between English and French with one click.

---

## Features

**Configuration**
- Role (access point, station, repeater, group member), SSID, WPA‑PSK key, hidden SSID,
  client isolation, roaming, pairing.
- Channel list or continuous range, 1/2/4/8 MHz width, primary channel, ACS,
  TX power, MCS, frame aggregation, beacon, DTIM, heartbeat, idle timeout, extra ACK timeout for long links
  (computed from the distance).
- Multicast settings for IPTV / video (MCS, width, extra copies, clear‑channel wait,
  multicast‑to‑unicast).
- Station management: disconnect, unpair, "paired stations only" whitelist.
- **Group configuration**: push SSID, key, frequencies, width and power to several nodes at once.
- Management IP per node: DHCP with automatic fallback address, or static. Optional DNS server.

**Monitoring**
- Dashboard: signal gauge, stations, radio traffic, temperature, RAM; link topology.
- 15‑minute history: RSSI, EVM, frames/s, chip temperature.
- Per station: radio rate (MCS, width, PHY rate), SNR, connection time.
- RAM usage of the system heap and of the bridge packet pool (current and peak).
- Node discovery: every bridge running WebCfg is listed, through cable and radio.

**Tools**
- Full‑screen **antenna alignment** mode (0.5 s refresh, best value, optional beep).
- **Site survey** (station role) and **noise floor per channel**.
- **Ping and traceroute** from the bridge itself, by IP or host name.

**Robustness**
- Compatible with stock Taixin bridges (the radio stack is untouched).
- Password protection (HTTP Basic, salted SHA‑256), CSRF protection, brute‑force throttling.
- Safe mode: if the web module does not survive 30 s on 3 boots in a row, it stays off
  on the next boot. The bridge and OTA update always remain available.
- French / English interface, remembered by the browser.

---

## Supported hardware

| Device | Status |
|---|---|
| Anjielo HaLow bridge, TXW8301, 868 MHz | ✅ tested |
| Other TXW8301 bridges built on Taixin's reference design | should work, untested |

The firmware relies on the Ethernet PHYs auto‑detected by the Taixin SDK
(IP101G, RTL8201F, SZ18201). A board with another PHY would lose Ethernet.
**Flash a single bridge first**, and keep a CKLink probe at hand as a safety net
(a Blue Pill STM32F103**C8** works and costs a few euros).

---

## Quick start

### 1. Get the firmware

**Option A — build it on GitHub (nothing to install)**
1. Fork this repository.
2. Open **Actions**, enable workflows, then **build → Run workflow**.
3. After about 1 minute, download the **halow-webcfg** artifact: it contains `halow-webcfg.bin`.

**Option B — build locally (Linux)**
```sh
make SDK=<path to hgSDK-v1.6.4.3-38054-wnb> CROSS=<toolchain>/bin/csky-elfabiv2-
```
See [`.github/workflows/build.yml`](.github/workflows/build.yml) for the exact, pinned
versions of the SDK and toolchain and their SHA‑256 checksums.

### 2. Flash

Use [RNode_Halow_OTA_Flasher](https://github.com/I-AM-ENGINEER/RNode_Halow_OTA_Flasher):

1. Connect **one bridge** to your PC, on a network with DHCP.
2. The stock bridge shows up with type "HGIC".
3. Choose **Flash RAW**, select `halow-webcfg.bin`, wait for `OK flash done`.
4. Never cut power while flashing.

OTA over Ethernet is part of Taixin's library and is not modified: the same tool
can later flash a new version, or the original firmware.

### 3. First login

| | |
|---|---|
| Address | Given by your DHCP server (host name `halow-xxxxxx`). Without DHCP, after 20 s: fallback **192.168.200.N**, N = 20 + (last MAC byte mod 200) |
| Login | `admin` / `admin` — change it, a banner reminds you |
| Serial log | The address is printed at boot: `webcfg: http://…/` |

Once one node is reachable, the **Nodes** page lists all the others.

**Factory reset**: *System → Factory reset* in the interface, or **hold the Pair button for
15 s** (a short press still starts pairing). In *System → Pair button* the button can
instead only reset (held 10 s, no pairing) or be disabled. Everything is erased, including the password;
the node comes back on DHCP with `admin` / `admin`.

Radio settings are **saved, then applied by a reboot** (about 10 s).
Management network settings are applied live.

---

## Regulations (Europe, 863–868 MHz)

In the EU, HaLow falls under the "wideband data transmission" entry of CEPT ERC/REC 70‑03
(Annex 3, band a1; EU decision 2022/180, band 84): **863–868 MHz, 25 mW (14 dBm) ERP,
occupied bandwidth above 600 kHz and up to 1 MHz**, duty cycle up to **10 % for access
points and 2.8 % for other devices**, with polite spectrum access. That means
**1 MHz channels** (863.5, 864.5, 865.5, 866.5, 867.5 MHz). Taixin's own channel plan for
"EU" uses the same five channels, and only 866.0 MHz for 2 MHz.

> ⚠️ **1 MHz channels do not work on the bridges tested so far** (Anjielo TXW8301 868 MHz,
> Taixin SDK v1.6.4.3): see [Known limitations](#known-limitations). Wider channels (2 MHz
> and more) are outside the wideband entry above. Neither the radio stack nor this firmware
> limits the duty cycle.

The interface warns about channels outside 863–868 MHz and power above 14 dBm, but
**you are responsible for complying with the rules of your country**. This is not legal advice.

---

## Known limitations

- **1 MHz channel width does not work** on the bridges tested so far (Anjielo TXW8301
  868 MHz, Taixin SDK v1.6.4.3), even on the 0.5 MHz grid with primary channel 0.
  2 MHz and 8 MHz work. The cause is not known yet; reports from other hardware are
  welcome (Hardware report issue). As MCS10 only exists in 1 MHz, it cannot be used either.
- 4 MHz has not been tested on real hardware.

## Limits

- **8 stations** max per access point (fixed in Taixin's library).
- **Memory**: the whole firmware runs from SRAM. The radio RX buffer is reduced from
  120 KB to 64 KB (SDK minimum) to leave packet buffers to the bridge. The build prints
  a RAM budget and fails if the bridge packet pool gets too small (`tools/mem_check.py`).
  Version 1.2: about 84 KB of packet pool (stock firmware: 158 KB).
- **Role switch**: by default the role is still set by the device's button/pin, as with
  the stock firmware. Tick "Force this role" to take it from the configuration.

---

## How it works

```
Ethernet ── gmac_bus.c ─┬─ Taixin WNB bridge (libtxw4002a.a, unchanged) ── HaLow radio
                        │      ▲ radio frames addressed to the node
                        └─ webcfg: lock-free queue → lwIP 2.1 (NO_SYS)
                                   → HTTP + JSON API → wnb_config / flash
```

The management interface has its own MAC and IP and is reachable from both sides of the
bridge. Bridged user traffic never goes through lwIP.

| Path | Content |
|---|---|
| `webcfg/` | The web configurator: frame hook, lwIP glue, HTTP server, JSON API, ping/traceroute, SDK bindings |
| `webcfg/lwip/` | lwIP 2.1 (Taixin variant, BSD licence), with the changes listed in `README.webcfg` |
| `www/index.html` | The interface (embedded gzip‑compressed into the firmware) |
| `patches/sdk-webcfg.patch` | The hooks added to 3 SDK files (`main.c`, `device.c`, `gmac_bus.c`), applied at build time |
| `tools/` | Image packer (byte‑identical to Taixin's `makecode.exe`), page embedder, RAM budget check |
| `tests/` | Unit tests, fuzzing, Linux test bench (TAP + simulated radio link), API and UI tests |

**SDK structure layouts** are taken from the DWARF data of Taixin's official ELF and
checked at compile time with `_Static_assert`. Before building, the CI checks that the
packer rebuilds Taixin's official image **byte for byte**.

### JSON API

All endpoints are under `/api/` and require authentication. POST requests also require
the header `X-Webcfg: 1`. Main endpoints: `status`, `config`, `radio`, `network`, `system`,
`password`, `nodes`, `align`, `history`, `scan`, `noise`, `sta`, `group`, `diag`,
`reboot`, `factory`. The full list is at the top of [`webcfg/webcfg_api.c`](webcfg/webcfg_api.c).

Discovery uses UDP broadcasts on ports 48555/48556.

---

## Tests

The core, lwIP and the web server also build for Linux (`tests/hostsim`) and run on a TAP
interface, with a simulated radio link between two nodes:

```sh
make -C tests/hostsim
# then see the header of each script in tests/ for the setup
python3 tests/api_test.py 10.99.0.2      # 60 API checks
python3 tests/api_v11_test.py            # tools, stations, multicast, group push
python3 tests/api_v12_test.py            # ping, traceroute, DNS
python3 tests/ui_test.py                 # full UI run in Chrome (Playwright)
```

All tests run under ASan/UBSan. The CI also runs unit tests and 300,000 fuzzed JSON inputs.

---

## Contributing

Bug reports, hardware reports ("works on my XYZ bridge") and pull requests are welcome.
See [CONTRIBUTING.md](CONTRIBUTING.md). Security issues: [SECURITY.md](SECURITY.md).

## Licence

HaLow WebCfg's own code is released under the **MIT licence** ([LICENSE](LICENSE)).
Third‑party parts (lwIP, Taixin SDK) keep their own terms: see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). The Taixin SDK is **not** included in
this repository; the build downloads it from LilyGO's public repository.

## Disclaimer

This project is not affiliated with Taixin, Anjielo or LilyGO. Flashing a third‑party
firmware may void your warranty and, in rare cases, brick a device. You use it at your
own risk.

## Credits

- [RNode_Halow_Firmware](https://github.com/I-AM-ENGINEER/RNode_Halow_Firmware) and its
  OTA flasher, which showed that these bridges can be reflashed over Ethernet.
- [LilyGO T‑Halow‑P4](https://github.com/Xinyuan-LilyGO/T-Halow-P4) for publishing the Taixin SDK.
- [lwIP](https://savannah.nongnu.org/projects/lwip/).
