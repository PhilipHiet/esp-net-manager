# esp-net-manager: Design

Date: 2026-12-21
Status: draft, awaiting approval (builder check done)

Labels: **(user)** = decided by the user. **(call)** = proposed by the designer, open to correction.

## 1. Intent

One network library for all of the user's ESP projects. It replaces per-project network code:

- **ESP32-RTL8201F devboard** (Arduino): becomes example `02_wifi_eth_manager` in the devboard repo.
- **esp32-hems** (ESP-IDF 6.1, same board): replaces `src/net/` and the network policies in `lib/core` later.
- **ESP8266 devices** (Arduino): WiFi only.

Why: network handling (Ethernet/WiFi failover, setup access point, WiFi and IP configuration through a web UI) should be maintained in exactly one place **(user)**. The same ESP32 code must run in hems and in the Arduino projects.

## 2. Goals

1. **Ethernet detection.** Ethernet is compiled in when the board defines `ETH_PHY_TYPE`, as the devboard JSON does **(user)**. If the PHY does not answer at runtime, the device runs WiFi-only. On ESP8266 Ethernet never exists.
2. **Ethernet wins** whenever it has an IP **(user)**. WiFi STA is the fallback.
3. **Failover with hold-off times.** Short dropouts and flapping links must not cause constant switching **(user)**. Timings are in §6.2.
4. **Web UI** **(user)**:
   - scan for WiFi networks;
   - set the WiFi network and the IP settings (DHCP or static, per interface);
   - show the network status.
5. **Save only after success.** WiFi credentials are written to flash only after a successful connection **(user)**. The same rule applies to IP settings **(call)** (§6.5).
6. **One stored WiFi network** **(user)**.
7. **Setup AP** opens when no network has an IP, with a captive portal **(user)**: details in §6.4.
8. **Embeddable UI.** Host firmware (e.g. hems) can show the network UI as a sub-page of its own web UI **(user)**. Mechanism: the web component in §7.
9. **Same code on ESP32 (Arduino and ESP-IDF) and ESP8266 (Arduino)** **(user)**.

## 3. Non-goals

- Several stored WiFi networks or roaming between them **(user: "for now")**. The data model should allow adding a list later without breaking the API.
- BLE provisioning, WPS, WPA Enterprise, IPv6 configuration, mDNS, OTA **(call)**.
- Migrating hems to this library. That is a separate project. This design must make it possible (§10).
- Ethernet on ESP8266. SPI Ethernet chips (W5500 etc.) are not needed now **(call)**. The driver interface should not rule them out.
- Publishing to GitHub, the PlatformIO registry or the ESP component registry. That is the user's call later.

## 4. Anti-goals: failures even if it technically works

- **Flip-flopping** between Ethernet and WiFi on a flaky cable or router.
- **Lock-out**: a typo in a static IP or a wrong WiFi password makes the device unreachable. There must always be a way back: revert, or the setup AP.
- **Disturbing Ethernet with the radio** (ESP32 errata, §5) during normal Ethernet operation.
- **Leaking secrets**: the WiFi password or the AP password must never appear in a GET response or a log line. The AP password is printed on serial exactly once at boot, the way hems does it.
- **Bloating the host**: hems is heap-constrained. The WiFi driver must not stay resident while unused (§5).
- **Requiring Node.js to use the library.** The built UI asset is committed.

## 5. Constraints

- **Framework versions (call, from research on 2026-12-21):**
  - ESP32: **ESP-IDF ≥ 6.1** only.
    - hems uses IDF 6.1.0.
    - Arduino-ESP32 **4.0.0** is built on IDF 6.1.1 and is available through the **pioarduino** platform (`pioarduino/platform-espressif32`, release 61.04.00).
    - The official PlatformIO `espressif32` platform ships Arduino-ESP32 **2.0.17 (IDF 4.4)**. It is **not supported**: its Ethernet API differs too much. Example 01 in the devboard repo still uses it and stays untouched. Example 02 switches to pioarduino.
  - ESP8266: Arduino core 3.1.x (`espressif8266` platform).
- **RTL8201 PHY.** In IDF 6 the PHY driver is the external component `espressif/rtl8201`; chip-specific PHY constructors were removed from IDF. hems already uses `espressif/rtl8201 ^1.1.0`.
- **ESP32 errata, RMII clock.** When the ESP32 generates the RMII clock itself (devboard: `ETH_CLOCK_GPIO17_OUT`), an active radio can make the clock unstable. Ethernet then comes up slowly or drops packets. hems works around this, documented in `esp32-hems/docs/superpowers/specs/2026-10-14-m6-hardening-design.md`:
  - the PHY is pinned to 10 Mbit/s half duplex while the radio is active;
  - the AP stops as soon as the Ethernet link comes up.

  This library must carry the same workaround. It is enabled automatically when the ESP32 outputs the RMII clock, and the host can override it.
- **Heap (hems).** On ESP32 the WiFi driver is fully deinitialized (`esp_wifi_stop()` + `esp_wifi_deinit()`) whenever no STA, AP or scan is active, as hems does today (~50 KB heap).
- **Dependencies.** Only ArduinoJson 7 for JSON. hems already pulls `bblanchon/arduinojson 7.4.3` as an IDF component. No ESPAsyncWebServer and no AsyncTCP.
  - ESP32: `esp_http_server`, used under both frameworks.
  - ESP8266: `ESP8266WebServer`, `DNSServer`, `LittleFS`.

## 6. Behavior

### 6.1 Interfaces and states

Top-level states:

| State | Meaning |
|---|---|
| `ETH` | Ethernet holds an IP and is the active interface. WiFi STA is off. |
| `WIFI` | WiFi STA holds an IP and is the active interface. Ethernet keeps running (if present) to detect its return. |
| `CONNECTING` | Nothing holds an IP yet, at boot or after loss. |
| `OFFLINE` | Nothing is configured or reachable. The setup AP is the only way in. |

The setup AP is an overlay. It can be active in `CONNECTING` or `OFFLINE`, and briefly after a successful apply (§6.4). On ESP32 with WiFi STA retrying it runs as AP+STA.

**Definition (call):** Ethernet counts as "has IP" only while its link is up. A static IP on an unplugged cable does not count, so unplugging the cable is always a way back to WiFi or the setup AP.

**AP client protection (call):** while a client is connected to the setup AP, WiFi STA retries pause. On ESP32 and ESP8266, AP+STA forces the AP onto the STA channel and connect attempts disturb the AP. The pause does not apply to an explicit apply job.

### 6.2 Failover timing (call: all values in a config struct, defaults below)

| Rule | Default |
|---|---|
| Eth→WiFi: start WiFi STA after Ethernet has had no IP for | 30 s |
| Boot: start WiFi STA if Ethernet has no IP after | 30 s (WiFi starts immediately when the board has no Ethernet or the PHY is missing) |
| WiFi→Eth: return to Ethernet after it has held an IP for | 10 s |
| Settle window after a PHY speed change (10M ↔ auto). Link and IP loss in this window do not count as failure | 60 s (hems `kSpeedSettleUs`) |
| Flap guard: if Ethernet loses its IP within 5 min of a return, the next return hold-off doubles | 10 s → 20 s → … max 10 min |
| Flap guard reset: hold-off returns to its base value after stable Ethernet for | 30 min |
| WiFi STA reconnect | driver auto-reconnect, exponential backoff 1 s → 60 s |

Sequence for **WiFi → Ethernet return** on the errata board:

1. On WiFi, Ethernet runs pinned at 10M because the radio is active.
2. Ethernet gets an IP and holds it for the return hold-off.
3. WiFi STA stops, and the WiFi driver is deinitialized.
4. The PHY goes back to auto-negotiation. The link restarts and the settle window starts.
5. If Ethernet has no IP by the end of the settle window, WiFi STA starts again. This counts as a flap.

### 6.3 Errata rules (ESP32 with ESP32-generated RMII clock)

- While any radio use is active (STA, AP, scan), the PHY is pinned to 10M half duplex.
- The PHY returns to auto-negotiation only when the radio is off and Ethernet holds an IP. Renegotiating during DHCP would break the acquisition (hems `PhySpeedPolicy`).
- **Scan or WiFi test while on Ethernet** **(call)** is allowed. The radio comes on, the PHY drops to 10M for the duration, and the UI shows a note that Ethernet is briefly slowed. Afterwards the radio is off and auto-negotiation is restored.
- Port hems `PhySpeedPolicy` and `ApFallbackPolicy` into the core. Their tests in `esp32-hems/test/test_net/` come along.

### 6.4 Setup AP and captive portal

- **When it opens:**
  - when no interface has had an IP for 60 s after boot or after loss **(call, hems default)**;
  - immediately when there is no Ethernet hardware and no stored WiFi network, because there is nothing to wait for.
- **When it closes:**
  - when Ethernet link comes up (errata, hems behavior). If no IP follows, it reopens after a backoff of 15 s, doubling, capped at 4 h. A new link-up resets the backoff.
  - when WiFi STA gets an IP.
  - **Exception (call):** after a successful WiFi apply made through the AP, the AP stays open 60 s more. This lets the UI show the new IP before the client loses the AP.
- **SSID:** `<prefix>-XXXX`, where XXXX is the last 2 MAC bytes in hex. The prefix is configurable, default `NetMgr`; hems uses `HEMS`.
- **Password:** WPA2. By default the library generates a random one on first boot, stores it, and prints it on serial at every boot. The host can supply its own; hems already has one in NVS.
- **Captive portal:**
  - a DNS responder answers every A query with the AP IP, only while the AP is active (ESP32: a small UDP responder on lwIP sockets; ESP8266: `DNSServer`);
  - OS detection URLs redirect with 302 to the portal URL. Minimum list: `/generate_204`, `/gen_204`, `/hotspot-detect.html`, `/library/test/success.html`, `/ncsi.txt`, `/connecttest.txt`, `/redirect`, `/canonical.html`.
  - The portal URL defaults to `/`. A host that owns `/` (hems) sets it to its own network sub-page.

### 6.5 Applying settings: test, then save

All changes go through one **apply job**. Only one job runs at a time; a second request while a job runs gets 409.

| Change | Test | Success | Failure |
|---|---|---|---|
| WiFi network (SSID, password, WiFi IP settings) | Connect STA with the new settings, in AP+STA if the AP is active | IP within 20 s. For a static IP: associated and gateway reachable (§6.6) | Restore the previous WiFi settings, report the reason: `auth_failed`, `no_ap_found`, `no_ip`, `gateway_unreachable` |
| Ethernet IP settings | Apply to the Ethernet netif | DHCP: lease within 20 s. Static: gateway reachable within 15 s | Restore the previous settings and report the reason |
| Hostname | none | Saved immediately, applied on the next (re)connect | — |
| Forget WiFi | none | Delete the stored network and stop STA | — |

- **Ethernet link down at apply time:** the change is rejected with `link_down`, unless the request sets `"untested": true`. The UI offers this as an advanced checkbox, "save without testing" **(call)**, so a static IP can be set before plugging in.
- **Changing WiFi while connected over that same WiFi:** the UI warns that the connection will drop. On success the device ends up on the new network and the client loses it. On failure the device reverts and the UI reconnects to the old IP.
- **Changing WiFi while on Ethernet:** the test runs under the errata rules (§6.3). After success the settings are saved and WiFi goes off again, because Ethernet wins.
- **Without a static gateway** (an isolated network): success means the IP was applied.

### 6.6 Gateway reachability (call)

Send an ARP request for the gateway IP through lwIP and check the ARP table. This works the same on IDF and ESP8266 (both lwIP) and needs no ICMP library. The builder may use ICMP instead if ARP proves unreliable.

### 6.7 Settings model

- **Hostname**, default `<ap_prefix>-XXXX`.
- **WiFi:** SSID (1–32 bytes), password (empty for an open network, or 8–63 chars), IP settings.
- **Ethernet:** IP settings.
- **IP settings:** `mode` = `dhcp` | `static`, plus ip, netmask, gateway (optional), dns (optional).
- **Storage:** behind a storage interface. Defaults:
  - ESP32: NVS namespace `netmgr`;
  - ESP8266: a LittleFS file `/netmgr.json`. The library mounts LittleFS if it isn't mounted yet.
  - A host can inject its own storage.
- Passwords are stored in plaintext. Flash encryption is the host's business.

## 7. Web: REST API and UI component

### 7.1 Hosting

- **ESP32:** `begin()` either starts its own `esp_http_server` on port 80, or takes the host's `httpd_handle_t` and registers its routes there. hems registers its handlers the same way, with 64 slots.
- **ESP8266:** the library uses its own `ESP8266WebServer`, or takes the host's `ESP8266WebServer&`.
- **Route prefix:** API routes go under a configurable prefix, default `/api/net`. The UI asset is served at `/net/ui.js`, configurable.
- **Auth callback:** `authorize(request, Access::Read | Access::Write) -> bool`. hems plugs in its admin-password Bearer check. With no callback everything is allowed, which is what the standalone example 02 uses **(call)**. Write requests that arrive through the setup AP are always allowed **(call)**: joining the AP already required its password.
- **No passwords in responses:** the API never returns any password. Configs expose `password_set: true|false`.

### 7.2 REST API (call: shape)

| Method | Path | Purpose |
|---|---|---|
| GET | `/status` | Active state and interface; per interface: link, speed/duplex, `errata_10m`, ip/netmask/gw/dns, MAC; WiFi SSID/RSSI/channel; AP active/SSID/clients; uptime; last 10 switch events with uptime stamps |
| GET | `/config` | Hostname, WiFi (ssid, `password_set`, ip), Ethernet ip, `eth_present` |
| PUT | `/config/wifi` | Starts an apply job. 202 Accepted |
| DELETE | `/config/wifi` | Forget the network |
| PUT | `/config/eth` | Starts an apply job. 202 Accepted. Accepts `untested` |
| PUT | `/config/hostname` | Save the hostname |
| GET | `/apply` | Job state: `idle` / `testing` / `succeeded` / `failed`, with reason, and the new IP on success |
| POST | `/scan` | Start a scan. 202 Accepted |
| GET | `/scan` | `running`, or results (ssid, rssi, channel, secure), deduplicated by SSID and sorted by RSSI |

JSON errors use `{"error":"<code>","message":"..."}`.

### 7.3 `<net-manager>` web component

- **Tech:** TypeScript, plain custom element with shadow DOM, no framework. The build (esbuild or vite) produces one minified, gzipped JS file. A script (Python, like hems `tools/embed_assets.py`) turns it into a generated C++ file that is committed. Size target ≤ 15 KB gzipped **(call)**.
- **Attributes and properties:**
  - `api-base`, default `/api/net`;
  - `lang`: `en` | `de`, default `en`;
  - `headers` property: an object, or a function returning one, merged into every fetch. hems sets `Authorization`.
- **Styling:** CSS custom properties, at least:
  - `--net-font`, `--net-fg`, `--net-bg`, `--net-muted`, `--net-accent`, `--net-danger`, `--net-radius`, `--net-gap`.

  Neutral defaults, with dark mode through `prefers-color-scheme`.
- **Polling:** `GET /status` every 5 s while the element is visible. No WebSocket.
- **Standalone page:** the library also serves a minimal HTML page (title, `<net-manager>`, the language picked from `navigator.language`). Example 02 and the setup AP use it.

Rough layout:

```
┌ Status ───────────────────────────────────────┐
│ Active: Ethernet  ● 100M full     up 3d 4h    │
│ IP 192.168.1.50/24  GW .1  DNS .1             │
│ WiFi: off (Ethernet active)                   │
│ Recent: 12:03 eth up · 11:58 wifi→eth · …     │
└───────────────────────────────────────────────┘
┌ WiFi ─────────────────────────────────────────┐
│ Network: HomeNet (saved)   [Forget]           │
│ [Scan]  ⚠ Ethernet slowed briefly during scan │
│  ▂▄▆█ HomeNet 🔒   ▂▄▆_ Guest 🔒   ▂▄__ Shop  │
│ Password [••••••]   IP (•) DHCP ( ) Static    │
│ [Connect & save]   → testing… ✓ 192.168.1.77  │
└───────────────────────────────────────────────┘
┌ Ethernet (only if present) ───────────────────┐
│ IP (•) DHCP ( ) Static  [ip][mask][gw][dns]   │
│ [ ] save without testing     [Apply]          │
└───────────────────────────────────────────────┘
┌ Device ─ Hostname [netmgr-3fa2] [Save] ───────┘
```

A manual SSID entry for hidden networks sits next to the scan list.

## 8. Architecture

### 8.1 Layers

- **core** (C++17, no platform headers, builds on `native`):
  - state machine and timers;
  - failover, AP, PHY-speed and flap policies;
  - apply-job state machine;
  - settings model, validation and JSON (de)serialization;
  - REST handler logic, against an abstract request/response;
  - status model.

  Driven by `tick(now_ms)` plus events from the adapter.
- **Ports** (interfaces the core calls):
  - `EthDriver`: start, link/IP events, PHY speed, apply IP;
  - `WifiDriver`: STA connect/stop, AP start/stop, scan, deinit, events;
  - `Storage`;
  - `HttpRouter`: register handlers, adapt request/response;
  - `DnsResponder`;
  - `Clock`, `Log`.
- **esp32 adapter:** IDF API only: `esp_eth` + `espressif/rtl8201`, `esp_wifi`, `esp_netif`, `esp_http_server`, NVS, lwIP. It compiles unchanged under `framework = espidf` and `framework = arduino` (pioarduino, Arduino 4.x). It owns a FreeRTOS task that runs `tick()` every 100 ms and handles events **(call)**.
  - Ethernet pin and PHY config comes from a struct. The Arduino example fills it from the board's `ETH_PHY_*` flags, and hems from `board_pins.h`.
- **esp8266 adapter:** Arduino `ESP8266WiFi`, `ESP8266WebServer`, `DNSServer`, `LittleFS`. There are no tasks, so the host calls `mgr.loop()` from `loop()`.

### 8.2 Public API sketch (call: final names are the builder's)

```cpp
#include <netmgr.h>

netmgr::Options opt;
opt.ap_ssid_prefix = "NetMgr";
opt.eth = netmgr::eth_from_board_flags();     // ESP32 + ETH_PHY_TYPE only
netmgr::Manager net(opt);

net.set_authorizer([](const netmgr::Request& r, netmgr::Access a) { return true; });
net.on_state_change([](const netmgr::Status& s) { /* log */ });

net.begin();               // own HTTP server
// net.begin(httpd);       // ESP32: register on host server
// net.begin(server);      // ESP8266: register on host ESP8266WebServer

void loop() { net.loop(); }  // required on ESP8266, no-op on ESP32
```

### 8.3 Repository layout (call)

```
esp-net-manager/
  library.json            PlatformIO: frameworks arduino+espidf, platforms espressif32+espressif8266
  CMakeLists.txt          ESP-IDF component
  idf_component.yml       deps: espressif/rtl8201, bblanchon/arduinojson
  LICENSE                 MIT
  src/netmgr/core/        portable
  src/netmgr/esp32/       IDF API (both frameworks)
  src/netmgr/esp8266/     Arduino
  src/netmgr/generated/   ui asset as C array (committed)
  web/                    TS source of <net-manager> + build/embed scripts
  test/                   native Unity tests for core
  examples/arduino-esp32-eth/   pioarduino, devboard
  examples/esp8266/             d1_mini
  examples/espidf/              devboard, framework = espidf
```

The devboard repo's `firmware-examples/02_wifi_eth_manager` pulls the library through `lib_deps`: a local path during development, a git URL after publishing.

## 9. Verification

- **Native unit tests** (`pio test -e native`):
  - all policies and timers, including flap guard and settle window;
  - the apply job: success, each failure reason, revert, the untested path, 409;
  - validation and JSON round-trips;
  - the ported hems policy tests.
- **Build matrix:** the three examples build without warnings.
- **Hardware access (user):** the implementer has no access to the boards and must not flash anything. Each task is verified by native tests and builds. On-device checks are explicit hand-off points: the user flashes, runs the steps, and reports serial output and observations back. The spike's runtime items (§12, items 2–3) are the first hand-off. Serial devices on the dev machine (`/dev/ttyACM0`, `/dev/ttyUSB0`) are not ESP boards.
- **Hardware acceptance** (manual, by the user, on the devboard and on an ESP8266). Base the list on hems `docs/hardware-acceptance.md` M0. At least:
  - boot with and without cable;
  - unplug and replug with hold-offs observed;
  - flapping cable;
  - setup AP plus captive portal on Android and iOS;
  - WiFi test success and wrong password;
  - static IP typo reverts;
  - scan while on Ethernet (10M then back to 100M);
  - UI embedded in a second test page with `headers` and custom CSS.

## 10. hems compatibility requirements

The migration is out of scope, but these must hold:

- AP SSID prefix and AP password can be supplied by the host.
- The library can register on an existing `httpd_handle_t`, and the host keeps its own handlers.
- Auth callback, portal URL override, and storage injection, because hems keeps network settings in its own system config today.
- Behavior matches hems `ApFallbackPolicy` and `PhySpeedPolicy`. Those move here.
- No WiFi driver memory while Ethernet is active.

## 11. Approaches considered

**Existing libraries (researched 2026-12-21).** None covers both the Arduino and IDF requirements and the errata:
- MycilaESPConnect: Arduino only, no errata handling, static IP via API only.
- gmag11/EthWiFiManager: no UI, no ESP8266, no license.
- tuanpmt/esp_wifi_manager: IDF only, WiFi only.
- tzapu/WiFiManager, khoih-prog: WiFi only.

The user chose a custom library. Ideas borrowed: Mycila's captive-portal detection endpoints and state naming; tuanpmt's REST shape.

**Platform split:**
- A. Three adapters (Arduino-ESP32 classes, ESP8266, IDF): natural for Arduino users, but hems and the devboard would run different ESP32 code. Rejected: that is the duplication the user wants to avoid.
- **B. Two adapters, ESP32 on the IDF API under both frameworks, plus ESP8266 Arduino: chosen (user).** One ESP32 code path for hems and the devboard. Risk: coexistence with the Arduino core (§12).
- C. Arduino as an IDF component inside hems: rejected for flash/RAM cost and hems hardening.
- Two separate libraries: rejected (user). hems would still keep its own copy.

**UI integration:**
- **A. Web component: chosen (user).** One UI for standalone and embedded use, styled through CSS variables.
- B. iframe: rejected. It looks foreign, and passing language, styling and auth in is awkward.
- C. API only, each host writes its own UI: rejected as the default because the UI logic would be duplicated. It stays possible, since the API is documented.

## 12. Risks: spike as a gated first phase (call)

Spike on the devboard with Arduino-ESP32 4.0 (pioarduino). Bring up Ethernet (RTL8201 via the IDF API), WiFi STA and `esp_http_server` directly, without using Arduino's `ETH`/`WiFi` classes. Check:

1. Does the `espressif/rtl8201` component link in an Arduino 4.0 project? Can the RTL8201 driver bundled with Arduino's `ETH` library be used instead?
2. Double init: `esp_netif_init()` and `esp_event_loop_create_default()` when Arduino already called them. Expected `ESP_ERR_INVALID_STATE`, to be tolerated.
3. Do Arduino's `Network`/`WiFi` event hooks and getters (`WiFi.localIP()`) still work, or interfere? If they break, the documented rule becomes "don't use `WiFi`/`ETH` with this library".
4. Is `esp_http_server` available in Arduino 4.0's prebuilt libs?
5. The ESP8266 example builds with `ESP8266WebServer` + ArduinoJson 7.

Execution of the spike:
- Items 1, 4 and 5 are build checks, which the implementer runs.
- Items 2 and 3, plus a smoke test of Ethernet and WiFi, need a flash on the devboard. These go to the user as a hand-off, see §9.

The implementation plan starts with this spike as a go/no-go gate. If 1 or 4 fail, stop and revisit the platform split with the user before any adapter work.

## 13. Left to the builder

Internal class and file names, exact JSON field names within the shape in §7.2, the web build tool, the CSS details, log wording, the hems-style AP password generation details, the DNS responder implementation, and the order of the hardware acceptance list.
