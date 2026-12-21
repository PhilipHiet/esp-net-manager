# esp-net-manager Plan 1: Coexistence Spike and Portable Core

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Prove that one IDF-API ESP32 adapter can run under Arduino-ESP32 4.0 (go/no-go gate), and build the hardware-free core: settings, validation, JSON, and all policies, unit-tested on the PC.

**Architecture:** Phase A is a throwaway spike on branch `spike/coexistence`. Only its results document reaches `main`. Phase B builds `src/netmgr/core/` on branch `feat/core`. This is pure C++17 with no platform headers. Each policy is a small class driven by `update(now_ms, inputs)` that returns an action, like the hems policies. Phase B does not depend on the spike outcome and may run before the user reports back. Adapters, the REST/manager orchestration, and the web UI follow in later plans.

**Tech Stack:** C++17 (gnu++17), ArduinoJson 7.4.3, PlatformIO `native` + Unity, pioarduino platform 61.04.00 (Arduino-ESP32 4.0.0 / ESP-IDF 6.1.1), `espressif8266` platform (Arduino core 3.1.x).

**Spec:** `docs/superpowers/specs/2026-12-21-esp-net-manager-design.md` (read §5, §6, §12 before starting).

## Global Constraints

- Repo: `~/source/esp-net-manager`. Work on branches: `spike/coexistence` (Phase A) and `feat/core` (Phase B). Commit locally only. No remote, never push.
- Commit messages: conventional format `<type>(<scope>): <subject>`, subject ≤ 50 chars, imperative, no period. No AI attribution lines or co-author trailers.
- **Never flash a board and never open serial ports.** `/dev/ttyACM0` and `/dev/ttyUSB0` are not ESP boards. On-device checks are user hand-offs.
- ESP32: ESP-IDF ≥ 6.1 only. Arduino via `platform = https://github.com/pioarduino/platform-espressif32/releases/download/61.04.00/platform-espressif32.zip`.
- Core code: namespace `netmgr`, under `src/netmgr/core/`, included as `"netmgr/core/<file>.h"`. No IDF, FreeRTOS or Arduino headers. No heap allocation in steady state: fixed `char[]` buffers, no `std::string` in the public types.
- Only external dependency: `bblanchon/ArduinoJson@7.4.3`.
- All timers use a `uint32_t now_ms` that wraps. Compare with `static_cast<uint32_t>(now - since) >= duration`, never `now >= deadline`.
- Code style: self-documenting, short comments only where intent isn't obvious. English only.
- hems policy code (`~/source/esp32-hems/lib/core/src/hems/net/`) is the same author's MIT code and may be ported verbatim with namespace changes.

## Review Focus

1. **`millis()` wraparound after 49.7 days.** Every timer must behave the same when `now_ms` crosses `0xFFFFFFFF`. Tests: Task 7 `test_failover_wraparound`, Task 9 `test_apply_timeout_across_wrap`.
2. **UTF-8 and quote characters in SSIDs.** An SSID is up to 32 *bytes*, not characters, and may contain `"` or `\`. Tests: Task 4 `test_ssid_utf8_32_bytes_ok`, Task 5 `test_wifi_request_ssid_33_bytes_rejected` and `test_wifi_request_ssid_with_quotes_roundtrip`.
3. **Corrupt or truncated stored settings** (power loss during a write, or an older format). Loading must fall back to defaults and never crash. Test: Task 5 `test_deserialize_truncated_blob_gives_defaults`.
4. **Nonsense static IPs:** a non-contiguous netmask, an IP equal to the network or broadcast address, a gateway outside the subnet. Each must be rejected with the right field. Test: Task 4 `test_static_ip_rejects_*`.
5. **Ethernet cable pulled during an Ethernet apply test.** The job must fail with `LinkDown` and restore the previous settings, not wait for a timeout. Test: Task 9 `test_eth_link_lost_during_test_fails_link_down`.

---

## Phase A: Coexistence spike (go/no-go gate)

Throwaway code. Success means the questions in spec §12 are answered and written down, not polished code.

### Task 1: ESP32 Arduino 4.0 spike firmware builds

**Files (branch `spike/coexistence`):**
- Create: `spike/esp32-coexist/platformio.ini`
- Create: `spike/esp32-coexist/boards/esp32-rtl8201f-devboard.json` (copy of `~/source/ESP32-RTL8201F-devboard/esp32-rtl8201f-devboard.json`)
- Create: `spike/esp32-coexist/src/main.cpp`
- Create: `spike/esp32-coexist/include/spike_secrets.example.h` (`#define SPIKE_SSID ""` / `#define SPIKE_PASS ""`)
- Create: `spike/.gitignore` (`.pio/`, `**/spike_secrets.h`)

- [ ] **Step 1: Create the branch**

Run: `git -C ~/source/esp-net-manager switch -c spike/coexistence`

- [ ] **Step 2: Write `platformio.ini`**

`[env:devboard]` with the pioarduino 61.04.00 platform URL (Global Constraints), `board = esp32-rtl8201f-devboard`, `framework = arduino`, `monitor_speed = 115200`.

- [ ] **Step 3: Write `src/main.cpp`**

`setup()` must, using only IDF APIs (`esp_netif`, `esp_event`, `esp_eth`, `esp_wifi`, `esp_http_server`) and never `ETH.begin()` or `WiFi.begin()`:
1. Call `esp_netif_init()` and `esp_event_loop_create_default()`. Log each return value by name, and treat `ESP_ERR_INVALID_STATE` as OK (spike item 2).
2. Bring up Ethernet. Copy the sequence from `~/source/esp32-hems/src/net/eth.cpp` lines 200–254: EMAC with MDC 23, MDIO 18, `EMAC_CLK_OUT` on GPIO 17; PHY `esp_eth_phy_new_rtl8201` at address 0, reset −1; netif glue; DHCP. Include `"esp_eth_phy_rtl8201.h"`.
3. Start WiFi STA with `SPIKE_SSID`/`SPIKE_PASS` from `spike_secrets.h` (`__has_include` fallback to the example file). Call `esp_wifi_set_storage(WIFI_STORAGE_RAM)`.
4. Start `esp_http_server` on port 80 with `GET /`. It returns plain text: the Ethernet and WiFi netif IPs from `esp_netif_get_ip_info`, plus `WiFi.localIP()` and `ETH.localIP()` as Arduino reports them.
5. Register `Network.onEvent(...)`, which logs every Arduino event id (spike item 3).

`loop()` prints the same status text as `GET /` every 5 s.

- [ ] **Step 4: Build**

Run: `cd spike/esp32-coexist && cp include/spike_secrets.example.h include/spike_secrets.h && ~/.platformio/penv/bin/pio run`
Expected: `[SUCCESS]`. **If it fails:** record the exact error, then try the fallbacks in this order, each as a separate attempt, recording each result:
- (a) Missing `esp_eth_phy_rtl8201.h`: add `custom_component_add = espressif/rtl8201@^1.1.0` (pioarduino hybrid compile).
- (b) Missing `esp_http_server.h`: same mechanism, using `custom_component_add = espressif/esp_http_server` if offered. Otherwise record it as failing.

- [ ] **Step 5: Record build results**

Note for spec §12 items 1 and 4: pass, or pass only with the fallback (which one, and the build time), or fail with the error. Also note the flash and RAM summary from the build output.

- [ ] **Step 6: Commit (spike branch)**

```bash
git add spike/
git commit -m "chore(spike): add esp32 arduino/idf coexistence spike"
```

### Task 2: ESP8266 spike builds

**Files (branch `spike/coexistence`):**
- Create: `spike/esp8266-build/platformio.ini` (`platform = espressif8266`, `board = d1_mini`, `framework = arduino`, `lib_deps = bblanchon/ArduinoJson@7.4.3`)
- Create: `spike/esp8266-build/src/main.cpp`: an `ESP8266WebServer` on port 80. `GET /` serializes a small ArduinoJson 7 document `{"ok":true,"heap":<ESP.getFreeHeap()>}`. Also `DNSServer` and `LittleFS.begin()` calls, so those libraries link.

- [ ] **Step 1: Build**

Run: `cd spike/esp8266-build && ~/.platformio/penv/bin/pio run`
Expected: `[SUCCESS]`. Record flash and RAM use (spec §12 item 5).

- [ ] **Step 2: Commit (spike branch)**

```bash
git add spike/esp8266-build
git commit -m "chore(spike): add esp8266 build spike"
```

### Task 3: User hand-off, results document, gate

**Files (branch `main`):**
- Create: `docs/superpowers/spike-results.md`

- [ ] **Step 1: Write the hand-off for the user**

Stop and send the user this checklist, with the path `spike/esp32-coexist` on branch `spike/coexistence`:
1. Copy `include/spike_secrets.example.h` to `include/spike_secrets.h`, fill in SSID and password, then flash with `pio run -t upload; pio device monitor`. Ethernet cable plugged in.
2. Report the boot log: the return values of `esp_netif_init` and `esp_event_loop_create_default`, the Ethernet link speed line, and whether both an Ethernet IP and a WiFi IP appear.
3. Report whether `WiFi.localIP()` and `ETH.localIP()` show the IDF addresses, and which `Network.onEvent` ids were logged.
4. Open `http://<eth-ip>/` and `http://<wifi-ip>/` in a browser, and report whether both answer.
5. Optional: `ping -c 200 <eth-ip>` with WiFi up. Report packet loss (errata baseline).

- [ ] **Step 2: Wait for the user's report.** Do not continue past this step without it.

- [ ] **Step 3: Write `docs/superpowers/spike-results.md`**

One section per spec §12 item (1–5): result, evidence (a log excerpt or build output), and consequence for the design. End with the verdict: **GO** (items 1 and 4 pass, with or without fallback) or **NO-GO**. If a fallback was needed, name the exact `platformio.ini` lines that every Arduino-ESP32 consumer of the library must carry.

- [ ] **Step 4: Commit on main**

```bash
git switch main
git add docs/superpowers/spike-results.md
git commit -m "docs(spike): record coexistence spike results"
```

- [ ] **Step 5: Gate.** On NO-GO, stop and bring the results to the user before any adapter plan is written. On GO, report it. Plan 2 (ESP32 adapter, manager, REST) builds on the recorded consequences.

---

## Phase B: Portable core

All Phase B tasks run on branch `feat/core`, created from `main`: `git switch main && git switch -c feat/core`.

Test command for every task: `~/.platformio/penv/bin/pio test -e native -f <test_dir>` from the repo root.

### Task 4: Library scaffold, core types, validation

**Files:**
- Create: `library.json`. Name `esp-net-manager`, version `0.1.0`, license `MIT`, `frameworks: ["arduino","espidf"]`, `platforms: ["espressif32","espressif8266"]`, dependency `bblanchon/ArduinoJson: 7.4.3`, `build.flags: ["-std=gnu++17"]`, `build.includeDir: "src"`, `build.srcDir: "src"`.
- Create: `platformio.ini` with `[env:native]`: `platform = native`, `test_framework = unity`, `test_build_src = yes`, `build_src_filter = +<netmgr/core/>`, `build_flags = -std=gnu++17 -Wall -Wextra -Werror -Isrc`, `lib_deps = bblanchon/ArduinoJson@7.4.3`.
- Create: `LICENSE` (MIT, copyright holder "Philip Hietschold", year 2026)
- Create: `.gitignore` (`.pio/`, `.vscode/`)
- Create: `src/netmgr/core/types.h`
- Create: `src/netmgr/core/validation.h`, `src/netmgr/core/validation.cpp`
- Test: `test/test_validation/test_main.cpp`

**Interfaces:**
- Produces (`types.h`):
  ```cpp
  namespace netmgr {
  struct Ipv4 { uint8_t octet[4] = {0, 0, 0, 0}; bool is_zero() const; bool operator==(const Ipv4&) const; };
  enum class IpMode : uint8_t { Dhcp, Static };
  struct IpSettings { IpMode mode = IpMode::Dhcp; Ipv4 ip, netmask, gateway, dns; };
  struct WifiSettings { char ssid[33] = {}; char password[64] = {}; IpSettings ip; bool configured() const; };
  struct Settings { char hostname[33] = {}; WifiSettings wifi; IpSettings eth; };
  enum class Interface : uint8_t { None, Eth, Wifi };
  }
  ```
- Produces (`validation.h`):
  ```cpp
  enum class FieldError : uint8_t { None, Ssid, Password, Hostname, Mode, Ip, Netmask, Gateway, Dns };
  bool parse_ipv4(const char* text, Ipv4& out);           // strict dotted quad, 0..255, no leading zeros, no spaces
  void format_ipv4(const Ipv4& ip, char (&out)[16]);
  FieldError validate_ip_settings(const IpSettings& s);   // Dhcp: always None
  FieldError validate_wifi(const WifiSettings& w);        // ssid 1..32 bytes; password empty or 8..63 bytes; then ip
  FieldError validate_hostname(const char* name);         // 1..32 chars, [A-Za-z0-9-], no leading/trailing '-'
  const char* field_name(FieldError e);                   // "ssid","password","hostname","mode","ip","netmask","gateway","dns"; None -> ""
  ```

- [ ] **Step 1: Write the failing tests** in `test/test_validation/test_main.cpp`

```cpp
test_parse_ipv4_valid()                 // "192.168.1.50" -> {192,168,1,50}; "0.0.0.0" ok
test_parse_ipv4_rejects()               // "", "1.2.3", "1.2.3.4.5", "256.1.1.1", "01.2.3.4", " 1.2.3.4", "1.2.3.4 ", "a.b.c.d" -> false
test_format_ipv4_roundtrip()            // format(parse("10.0.0.255")) == "10.0.0.255"
test_dhcp_ignores_fields()              // mode Dhcp with garbage ip -> None
test_static_ip_ok()                     // 192.168.1.50/255.255.255.0 gw .1 dns .1 -> None; gateway and dns zero -> None
test_static_ip_rejects_zero_ip()        // -> Ip
test_static_ip_rejects_noncontiguous_mask() // 255.0.255.0 -> Netmask; 0.0.0.0 -> Netmask
test_static_ip_rejects_network_and_broadcast() // .0 and .255 in /24 -> Ip
test_static_ip_rejects_gateway_outside_subnet() // gw 192.168.2.1 in 192.168.1.0/24 -> Gateway
test_ssid_utf8_32_bytes_ok()            // 16 x "ä" (32 bytes) ok; "" -> Ssid
test_ssid_unterminated_rejected()       // ssid filled with 33 non-NUL bytes (strnlen == 33) -> Ssid
test_password_lengths()                 // "" ok (open); 7 -> Password; 8 ok; 63 ok; 64 -> Password
test_hostname_rules()                   // "netmgr-3fa2" ok; "-a", "a-", "", "a_b", 33 chars -> Hostname
test_field_names()                      // field_name(FieldError::Gateway) == "gateway"
```

A 33-byte SSID from the API is rejected at the parse layer (Task 5).

- [ ] **Step 2: Run, verify they fail to compile/link**

Run: `~/.platformio/penv/bin/pio test -e native -f test_validation`
Expected: FAIL (undefined references).

- [ ] **Step 3: Implement `types.h` and `validation.{h,cpp}`** per the Interfaces block. Netmask is contiguous when its host-order inverse plus one is a power of two. "Network address" means `ip & mask == ip`; "broadcast" means `ip | ~mask == ip`. Skip both checks for a /31 or /32 mask.

- [ ] **Step 4: Run, verify they pass**

Run: `~/.platformio/penv/bin/pio test -e native -f test_validation`
Expected: all PASS, no warnings.

- [ ] **Step 5: Commit**

```bash
git add library.json platformio.ini LICENSE .gitignore src/netmgr/core/types.h src/netmgr/core/validation.* test/test_validation
git commit -m "feat(core): add settings types and validation"
```

### Task 5: Settings JSON (API views and storage blob)

**Files:**
- Create: `src/netmgr/core/settings_json.h`, `src/netmgr/core/settings_json.cpp`
- Test: `test/test_settings_json/test_main.cpp`

**Interfaces:**
- Consumes: `Settings`, `WifiSettings`, `IpSettings`, `FieldError`, `parse_ipv4`, `format_ipv4`, `validate_*` from Task 4.
- Produces:
  ```cpp
  // API view, never contains a password.
  // {"hostname":"..","eth_present":bool,
  //  "wifi":{"ssid":"..","password_set":bool,"ip":IP},"eth":{"ip":IP}}
  // IP = {"mode":"dhcp"|"static","ip":"..","netmask":"..","gateway":"..","dns":".."}, zero address -> ""
  void write_config_json(const Settings& s, bool eth_present, JsonObject out);

  // PUT /config/wifi body: {"ssid":"..","password":"..","ip":IP}. Missing "password" keeps
  // current.password when ssid equals current.ssid, else empty. Missing "ip" -> DHCP. Validates.
  FieldError parse_wifi_request(JsonVariantConst body, const WifiSettings& current, WifiSettings& out);
  // PUT /config/eth body: {"ip":IP,"untested":bool?}. Validates.
  FieldError parse_eth_request(JsonVariantConst body, IpSettings& out, bool& untested);
  // PUT /config/hostname body: {"hostname":".."}. Validates.
  FieldError parse_hostname_request(JsonVariantConst body, char (&out)[33]);

  // Storage blob, includes the password: {"v":1,"hostname":..,"wifi":{"ssid","password","ip"},"eth":{"ip"}}.
  // Returns bytes written (without NUL), 0 if cap is too small.
  size_t serialize_settings(const Settings& s, char* buf, size_t cap);
  // false (and out = Settings{}) on parse error, wrong "v", or any field failing validation.
  bool deserialize_settings(const char* buf, size_t len, Settings& out);
  ```

- [ ] **Step 1: Write the failing tests**

```cpp
test_config_json_hides_password()             // serialized output contains no "password" key value; password_set true
test_config_json_zero_addresses_empty()       // DHCP settings -> "ip":"" etc.
test_wifi_request_keeps_password_same_ssid()  // body without "password", same ssid -> out.password == current.password
test_wifi_request_drops_password_new_ssid()   // body without "password", other ssid -> out.password == ""
test_wifi_request_ssid_33_bytes_rejected()    // -> FieldError::Ssid
test_wifi_request_ssid_with_quotes_roundtrip() // ssid `a"b\c` parses and survives serialize/deserialize
test_wifi_request_bad_static_ip()             // {"ip":{"mode":"static","ip":"1.2.3"}} -> FieldError::Ip
test_wifi_request_bad_mode()                  // "mode":"auto" -> FieldError::Mode
test_eth_request_untested_flag()              // untested true parsed; absent -> false
test_hostname_request_invalid()               // "a_b" -> FieldError::Hostname
test_storage_roundtrip()                      // full Settings incl. password and static IPs round-trips equal
test_serialize_cap_too_small_returns_zero()
test_deserialize_truncated_blob_gives_defaults() // first half of a valid blob -> false, out == Settings{}
test_deserialize_wrong_version_gives_defaults()  // "v":2 -> false
```

- [ ] **Step 2: Run, verify fail.** `pio test -e native -f test_settings_json` → FAIL.
- [ ] **Step 3: Implement** `settings_json.{h,cpp}` with ArduinoJson 7 (`JsonDocument`). Copy strings with explicit length checks; reject an SSID over 32 bytes before copying.
- [ ] **Step 4: Run, verify pass.** All PASS.
- [ ] **Step 5: Commit**

```bash
git add src/netmgr/core/settings_json.* test/test_settings_json
git commit -m "feat(core): add settings json views and storage blob"
```

### Task 6: PHY speed policy and setup-AP policy

**Files:**
- Create: `src/netmgr/core/phy_speed_policy.{h,cpp}`: a verbatim port of hems `PhySpeedPolicy` into namespace `netmgr`.
- Create: `src/netmgr/core/ap_policy.{h,cpp}`: a port of hems `ApFallbackPolicy` with the extensions below.
- Test: `test/test_policies/test_main.cpp`. Port all PHY and AP tests from `~/source/esp32-hems/test/test_net/test_main.cpp`, adapted to the new signature, plus the new tests.

**Interfaces:**
- Produces:
  ```cpp
  enum class PhySpeedAction : uint8_t { None, Force10M, RestoreAuto };
  class PhySpeedPolicy { public: PhySpeedAction update(bool radio_active, bool eth_has_ip); void on_action_failed(PhySpeedAction a); };

  enum class ApAction : uint8_t { None, Start, Stop };
  struct ApTimings {
      uint32_t open_delay_ms = 60000;
      uint32_t link_backoff_initial_ms = 15000;
      uint32_t link_backoff_max_ms = 4u * 3600u * 1000u;
      uint32_t linger_ms = 60000;
  };
  class ApPolicy {
  public:
      explicit ApPolicy(const ApTimings& t = {});
      // any_ip: Ethernet (with link) or WiFi STA holds an IP.
      // nothing_to_wait_for: no Ethernet hardware and no stored WiFi -> open at once.
      ApAction update(uint32_t now_ms, bool any_ip, bool eth_link_up, bool nothing_to_wait_for);
      void hold_open(uint32_t now_ms);      // successful apply via AP: no Stop for linger_ms on any_ip
      void on_start_failed(uint32_t now_ms);
      bool active() const;
  };
  ```
  Semantics: hems behavior with `eth_has_ip` replaced by `any_ip`. A rising `eth_link_up` always stops the AP, even during linger (errata). Linger only suppresses the Stop that `any_ip` would cause. After linger expires with `any_ip` still true, Stop.

- [ ] **Step 1: Write the failing tests:** the ported hems tests, plus:

```cpp
test_ap_opens_immediately_when_nothing_to_wait_for() // update(0,false,false,true) == Start
test_ap_stops_on_wifi_ip()                           // open, then any_ip true -> Stop
test_ap_linger_keeps_open_then_stops()               // active, hold_open(t), any_ip true at t+1 -> None; at t+60000 -> Stop
test_ap_link_rise_stops_even_during_linger()         // active, hold_open, eth_link_up rises -> Stop
```

- [ ] **Step 2: Run, verify fail.** `pio test -e native -f test_policies` → FAIL.
- [ ] **Step 3: Implement** both classes.
- [ ] **Step 4: Run, verify pass.**
- [ ] **Step 5: Commit**

```bash
git add src/netmgr/core/phy_speed_policy.* src/netmgr/core/ap_policy.* test/test_policies
git commit -m "feat(core): port phy speed and setup ap policies"
```

### Task 7: Failover policy and switch event log

**Files:**
- Create: `src/netmgr/core/failover_policy.{h,cpp}`
- Create: `src/netmgr/core/event_log.{h,cpp}`
- Test: `test/test_failover/test_main.cpp`

**Interfaces:**
- Consumes: `Interface` (Task 4).
- Produces:
  ```cpp
  struct FailoverTimings {
      uint32_t eth_to_wifi_ms = 30000;
      uint32_t boot_wifi_delay_ms = 30000;
      uint32_t return_holdoff_ms = 10000;
      uint32_t return_holdoff_max_ms = 600000;
      uint32_t settle_ms = 60000;
      uint32_t flap_window_ms = 300000;
      uint32_t stable_reset_ms = 1800000;
  };
  struct FailoverInput { uint32_t now_ms; bool eth_present; bool eth_has_ip; bool wifi_configured; bool wifi_has_ip; };
  class FailoverPolicy {
  public:
      explicit FailoverPolicy(const FailoverTimings& t = {});
      bool update(const FailoverInput& in);         // true = failover wants WiFi STA running
      Interface active() const;                     // result of the last update
      void on_phy_reconfigured(uint32_t now_ms);    // starts the settle window
      uint32_t current_return_holdoff_ms() const;
  };

  struct SwitchEvent { uint32_t uptime_ms; Interface from; Interface to; };
  class EventLog {
  public:
      static constexpr size_t kCapacity = 10;
      void record(uint32_t now_ms, Interface from, Interface to);
      size_t size() const;
      const SwitchEvent& at(size_t i) const;        // 0 = newest
  };
  ```
  Rules (spec §6.2):
  - No Ethernet hardware: want STA ⇔ `wifi_configured`. Active = Wifi when `wifi_has_ip`.
  - At boot, Ethernet present: want STA once Ethernet has had no IP for `boot_wifi_delay_ms`.
  - On Ethernet, the IP is lost: want STA after `eth_to_wifi_ms` without an IP.
  - On WiFi, with STA wanted: Ethernet holds its IP for `current_return_holdoff_ms` → STA no longer wanted, active = Eth. While STA is wanted and WiFi has an IP, active stays Wifi even if Ethernet has an IP.
  - Settle window (from `on_phy_reconfigured`): loss of the Ethernet IP is ignored inside it. If there is no Ethernet IP when it ends, want STA immediately and count a flap.
  - Flap: the Ethernet IP is lost within `flap_window_ms` of a return → the hold-off doubles, capped at `return_holdoff_max_ms`. Ethernet holds its IP continuously for `stable_reset_ms` → the hold-off resets to `return_holdoff_ms`.
  - `wifi_configured == false` → never want STA.

- [ ] **Step 1: Write the failing tests**

```cpp
test_no_eth_hw_wants_sta_immediately()
test_no_eth_hw_unconfigured_never_wants_sta()
test_boot_waits_30s_for_eth_ip()            // t=29999 false, t=30000 true
test_eth_ip_at_boot_never_starts_sta()      // active == Eth
test_short_eth_dropout_no_switch()          // IP lost 29 s then back -> never true
test_eth_loss_starts_sta_after_30s()
test_return_after_10s_stable_eth()          // on wifi, eth ip from t -> still true at t+9999, false at t+10000, active Eth
test_active_stays_wifi_during_holdoff()
test_settle_ignores_loss_then_falls_back()  // on_phy_reconfigured(t); loss at t+1 ignored; no ip at t+60000 -> true, holdoff 20000
test_flap_doubles_holdoff_capped()          // repeated flaps: 10k,20k,40k,...,600000 cap
test_stable_30min_resets_holdoff()
test_unconfigured_wifi_never_wanted_with_eth_loss()
test_failover_wraparound()                  // same sequence as test_eth_loss_starts_sta_after_30s starting at now=0xFFFFF000
test_event_log_newest_first_and_capacity()  // 12 records -> size 10, at(0) is the 12th
```

- [ ] **Step 2: Run, verify fail.** `pio test -e native -f test_failover` → FAIL.
- [ ] **Step 3: Implement** both classes.
- [ ] **Step 4: Run, verify pass.**
- [ ] **Step 5: Commit**

```bash
git add src/netmgr/core/failover_policy.* src/netmgr/core/event_log.* test/test_failover
git commit -m "feat(core): add failover policy and switch log"
```

### Task 8: STA reconnect backoff

**Files:**
- Create: `src/netmgr/core/sta_reconnect.{h,cpp}`
- Test: `test/test_sta_reconnect/test_main.cpp`

**Interfaces:**
- Produces:
  ```cpp
  class StaReconnect {
  public:
      static constexpr uint32_t kInitialMs = 1000;
      static constexpr uint32_t kMaxMs = 60000;
      bool due(uint32_t now_ms, bool ap_has_clients) const;  // never due while AP has clients; first attempt due at once
      void on_attempt(uint32_t now_ms);                      // next attempt after current delay, then delay doubles (cap)
      void on_connected();                                   // delay back to kInitialMs, next attempt due at once
  };
  ```
  Apply jobs bypass this class entirely. The manager (Plan 2) connects directly for a job.

- [ ] **Step 1: Write the failing tests**

```cpp
test_first_attempt_due_immediately()
test_backoff_doubles_to_cap()        // delays 1000,2000,4000,...,60000,60000
test_paused_while_ap_has_clients()   // due(...) false even when the delay elapsed
test_connected_resets()
```

- [ ] **Step 2: Run, verify fail.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run, verify pass.**
- [ ] **Step 5: Commit**

```bash
git add src/netmgr/core/sta_reconnect.* test/test_sta_reconnect
git commit -m "feat(core): add sta reconnect backoff"
```

### Task 9: Apply job state machine

**Files:**
- Create: `src/netmgr/core/apply_job.{h,cpp}`
- Test: `test/test_apply_job/test_main.cpp`

**Interfaces:**
- Consumes: `IpSettings`, `IpMode` (Task 4).
- Produces:
  ```cpp
  enum class ApplyKind : uint8_t { Wifi, Eth };
  enum class ApplyState : uint8_t { Idle, Testing, Succeeded, Failed };
  enum class ApplyReason : uint8_t { None, AuthFailed, NoApFound, NoIp, GatewayUnreachable, LinkDown };
  enum class StartResult : uint8_t { Started, Busy, LinkDown };
  enum class WifiFailure : uint8_t { None, AuthFailed, NoApFound };
  enum class ApplyCommand : uint8_t { None, ApplyCandidate, CheckGateway, PersistCandidate, RestorePrevious };
  struct ApplyTimings {
      uint32_t wifi_timeout_ms = 20000;
      uint32_t eth_dhcp_timeout_ms = 20000;
      uint32_t eth_gateway_timeout_ms = 15000;
      uint32_t gateway_check_interval_ms = 1000;
  };
  struct ApplyObservation { bool link_up; bool has_ip; bool gateway_reachable; WifiFailure wifi_failure; };
  class ApplyJob {
  public:
      explicit ApplyJob(const ApplyTimings& t = {});
      // Busy while Testing. LinkDown: Eth, link down, !untested (no job started).
      StartResult start(ApplyKind kind, uint32_t now_ms, const IpSettings& candidate, bool untested, bool link_up);
      ApplyCommand update(uint32_t now_ms, const ApplyObservation& obs);
      ApplyState state() const;
      ApplyReason reason() const;
      ApplyKind kind() const;
  };
  ```
  Command sequence:
  - The first `update` after `start` returns `ApplyCandidate`, exactly once.
  - Untested (Eth only): the next update returns `PersistCandidate` → Succeeded.
  - Otherwise the job waits for `has_ip`. If the candidate is static with a non-zero gateway, it then emits `CheckGateway` at most every `gateway_check_interval_ms` until `gateway_reachable`.
  - Success → `PersistCandidate`, state Succeeded.
  - WiFi: `wifi_failure` ≠ None → `RestorePrevious`, Failed with the matching reason.
  - Eth: the link drops after start → `RestorePrevious`, Failed `LinkDown`.
  - Timeout → `RestorePrevious`, Failed `GatewayUnreachable` if an IP was seen, else `NoIp`. Timeouts: WiFi `wifi_timeout_ms` total; Eth DHCP `eth_dhcp_timeout_ms`; Eth static `eth_gateway_timeout_ms`.
  - Static without a gateway: success when `has_ip` (Eth also requires `link_up`).
  - Succeeded and Failed persist until the next `start`.

- [ ] **Step 1: Write the failing tests**

```cpp
test_start_busy_while_testing()
test_eth_link_down_rejected_unless_untested()
test_untested_eth_applies_then_persists()
test_wifi_dhcp_success()                      // ApplyCandidate, None..., has_ip -> PersistCandidate, Succeeded
test_wifi_auth_failed_restores()              // -> RestorePrevious, reason AuthFailed
test_wifi_no_ap_found_restores()
test_wifi_timeout_no_ip()                     // t+20000 -> RestorePrevious, NoIp
test_static_gateway_checked_then_persisted()  // CheckGateway emitted, not more often than 1000 ms; reachable -> PersistCandidate
test_static_gateway_unreachable_eth_15s()     // -> RestorePrevious, GatewayUnreachable at t+15000
test_static_without_gateway_success_on_ip()
test_eth_link_lost_during_test_fails_link_down()
test_apply_timeout_across_wrap()              // start at 0xFFFFF000, timeout fires at +20000
test_new_job_after_finished()                 // Succeeded/Failed -> start returns Started
```

- [ ] **Step 2: Run, verify fail.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run, verify pass.** Then run the full suite: `~/.platformio/penv/bin/pio test -e native`. Expected: all test dirs PASS, no warnings.
- [ ] **Step 5: Commit**

```bash
git add src/netmgr/core/apply_job.* test/test_apply_job
git commit -m "feat(core): add apply job state machine"
```

---

## Out of scope for this plan (next plans)

- **Plan 2:** port interfaces, the `Manager` orchestration (composing the policies, AP linger on a WiFi apply via the AP, the radio-active signal for `PhySpeedPolicy`), status model and REST handlers, the ESP32 adapter, the captive-portal DNS, the Arduino-ESP32 and ESP-IDF examples, and the devboard example 02 wiring.
- **Plan 3:** the ESP8266 adapter and example.
- **Plan 4:** the `<net-manager>` web component, its build and embed, and the standalone page.
