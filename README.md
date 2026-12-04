# ESPHome BLE ADV proxy — RW.LIGHT experimental 0.1.0

An opt-in extension of [NicoIIT/esphome-ble_adv_proxy](https://github.com/NicoIIT/esphome-ble_adv_proxy), for classic ESP32 Bluetooth proxies running ESPHome **2026.10.0** and ESP-IDF **5.5.6**. Compatible with the existing RW.LIGHT beta 2 API services. Experimental source code, not a precompiled firmware binary.

## Install directly from GitHub

Test on one ESP32 first. Save the original device YAML and known-good firmware. Keep the existing ESPHome version, board, framework, Wi-Fi, encryption, OTA, scanning and Bluetooth connection settings.

Replace only the original ble_adv_proxy source entry with:

```yaml
external_components:
  - source: github://Kosztyk/esphome-ble_adv_proxy
    components: [ble_adv_proxy]
    refresh: 0s
```

Merge these options into the existing API section, retaining encryption:

```yaml
api:
  custom_services: true
  homeassistant_services: true
```

Configure the component:

```yaml
ble_adv_proxy:
  use_max_tx_power: true
  rw_light:
    enabled: true
    scan_response_name: "RWBCLIGHT"
    advertising_interval: 30ms
    command_duration: 750ms
    pairing_duration: 2000ms
    continuous_advertising: true
    advertise_only_on_request: true
```

Keep any existing adapter_name or name_sensor overrides. Use ESPHome Device Builder to validate and compile before installing wirelessly. No additional application, Docker volume, proxy or Home Assistant integration is required.

After installation, logs should show RW.LIGHT on-demand mode enabled, interval 48 units (0.625 ms), control 750 ms, pairing 2000 ms and scan response 0a09525742434c49474854. Check ordinary Bluetooth discovery and an existing GATT connection before and after sending light commands. Do not update the remaining proxies until the experimental firmware passes physical testing.

## Firmware behavior

- CRC-valid RW.LIGHT packets (Android 0xFF and iOS 0x03 wrappers) use a single continuous advertising session per service invocation. Group pair/unpair 0x76/0x78 and individual pair 0xF4 use the longer duration; possible removal opcodes 0xF5/0xF8 are classified similarly, but not confirmed by capture.
- Separate complete-local-name scan response, unchanged 31-byte advertisement, independent interval and duration. Existing connectable/scannable ADV_IND mode and public address retained. No always-on advertising.
- GAP state machine waits for data, scan response, advertising start and stop completion. Clears scan response after stopping. Bounded advertising-only recovery; ambiguous results fault-latch advertising until restart or actual BLE stack reinitialization. Failed stop cannot guarantee that advertising stopped. No automatic reset of Bluetooth/Wi-Fi or GATT disconnections.
- Uses official ESPHome GAP callbacks, not a replacement global GAP callback. Normal scanning and GATT callbacks remain independent. Advertising TX power only is changed (P9 on classic ESP32).
- Legacy setup_svc_v0, adv_svc and adv_svc_v1 names and parameter types retained. Non-RW packets preserve requested duration and repetitions but now use acknowledged GAP operations. Extra raw receive event esphome.ble_adv.raw_adv retains orig/raw; native Bluetooth proxy handles full scan data.
- Bounded queues: 128 TX jobs / 30 seconds airtime, 128 extra RX items, 256 duplicate cache entries. Extra RX may be dropped under load; max 16 reports processed per loop.
- Rejects configurations with competing legacy advertisers esp32_ble_beacon, esp32_ble_server or esp32_improv. Standard Bluetooth proxy remains supported by design.
- Schema: interval 20–100 ms, durations 100–5000 ms, pairing duration >= command duration, name 1–29 UTF-8 bytes. RW mode is disabled by default; enabling requires continuous and on-demand mode.

## Diagnostics

Listen to esphome.ble_adv.tx_status in Home Assistant Developer Tools → Events. Fields: raw, status, reason, duration_ms. gap_complete means GAP start, stop and scan-response cleanup acknowledged; it is not evidence that the physical lamp responded.

RW.LIGHT beta 2 can continue using its existing API. For copied mobile controllers, choose the Long pairing preset and test physical response before saving. Sequence handling in beta 2 is unchanged.

## Rollback

Restore the original external component GitHub source and remove rw_light from the original YAML. Rebuild and install with the same ESPHome version. Merely disabling rw_light does not undo the generic state-machine changes. Use serial recovery if OTA fails.

## Validation and limitations

Run bash tests/run_host_tests.sh with g++ and Python. Host-side C++ mock tests and Python syntax checks passed; see TEST_RESULTS.txt. ESPHome/ESP-IDF API definitions were reviewed, but full target firmware compilation, physical RF timing, lamp response and concurrent GATT performance have not yet been verified. Reproducing the iPhone scan response and continuous timing together is an experiment, not a proven fix. Shared radio resources can still introduce contention. No household-specific controller identifiers or captured packets are in the test fixtures.

## License and sources

Derived from NicoIIT/esphome-ble_adv_proxy (MIT, copyright 2025 NicoIIT). See LICENSE. Checked against [ESPHome 2026.10.0 GAP registration](https://github.com/esphome/esphome/blob/2026.10.0/esphome/components/esp32_ble/__init__.py), [GAP dispatch](https://github.com/esphome/esphome/blob/2026.10.0/esphome/components/esp32_ble/ble.cpp), [native API](https://github.com/esphome/esphome/blob/2026.10.0/esphome/components/api/custom_api_device.h), and [ESP-IDF 5.5.6 GAP API](https://github.com/espressif/esp-idf/blob/v5.5.6/components/bt/host/bluedroid/api/esp_gap_ble_api.c).
