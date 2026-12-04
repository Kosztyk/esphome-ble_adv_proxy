// Derived from NicoIIT/esphome-ble_adv_proxy, MIT. See LICENSE.
#include "ble_adv_proxy.h"
#include "rw_packet.h"
#include "esphome/core/application.h"
#include "esphome/core/alloc_helpers.h"
#include "esphome/core/helpers.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include <esp_err.h>
#include <esp_bt.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace esphome::ble_adv_proxy {
static constexpr const char *TAG = "ble_adv_proxy";
static constexpr const char *ADV_RECV_EVENT = "esphome.ble_adv.raw_adv";
static constexpr const char *TX_EVENT = "esphome.ble_adv.tx_status";
static constexpr size_t MAX_TX_QUEUE = 128, MAX_RX_QUEUE = 128, MAX_DUPE_QUEUE = 256;
static constexpr size_t MAX_RX_PER_LOOP = 16;
static constexpr uint32_t MAX_QUEUED_MS = 30000, GAP_TIMEOUT_MS = 1500;
static constexpr unsigned MAX_STOP_ATTEMPTS = 3;
static constexpr uint32_t MAX_IGNORE_MS = 600000;

// Wrap-safe for all of our bounded intervals.
static bool due(uint32_t now, uint32_t deadline) { return int32_t(now - deadline) >= 0; }
static bool bounded(float v, float low, float high) { return std::isfinite(v) && v >= low && v <= high; }
static bool parse_packet(const std::string &hex, BleAdvParam &packet) {
  if (hex.empty() || hex.size() % 2 || hex.size() > 2 * MAX_PACKET_LEN) return false;
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  packet.len_ = hex.size() / 2;
  for (size_t i = 0; i < packet.len_; ++i) {
    int a = nibble(hex[2*i]), b = nibble(hex[2*i+1]);
    if (a < 0 || b < 0) return false;
    packet.buf_[i] = uint8_t((a << 4) | b);
  }
  return true;
}
BleAdvParam::BleAdvParam(const uint8_t *buf, size_t len, uint32_t duration)
    : duration_(duration), len_(std::min(MAX_PACKET_LEN, len)) {
  std::copy(buf, buf + len_, buf_);
}

void BleAdvProxy::set_rw_light(bool enabled, const std::string &name, uint32_t interval,
                               uint32_t command, uint32_t pairing) {
  rw_enabled_ = enabled;
  rw_interval_ = uint16_t((interval * 8 + 2) / 5);  // 0.625 ms units
  command_ms_ = command;
  pairing_ms_ = pairing;
  scan_response_.clear();
  scan_response_.push_back(uint8_t(name.size() + 1));
  scan_response_.push_back(0x09);  // Complete Local Name
  scan_response_.insert(scan_response_.end(), name.begin(), name.end());
}
void BleAdvProxy::setup() {
  this->register_service(&BleAdvProxy::on_setup_v0, "setup_svc_v0", {"ignored_duration", "ignored_cids", "ignored_macs"});
  this->register_service(&BleAdvProxy::on_advertise_v0, "adv_svc", {"raw", "duration"});
  this->register_service(&BleAdvProxy::on_advertise_v1, "adv_svc_v1", {"raw", "duration", "repeat", "ignored_advs", "ignored_duration"});
  scan_result_lock_ = xSemaphoreCreateMutex();
  if (scan_result_lock_ == nullptr) ESP_LOGE(TAG, "Raw receive queue mutex allocation failed");
  if (sensor_name_->state.empty()) sensor_name_->state = App.get_name();
  sensor_name_->publish_state(sensor_name_->state);
}
void BleAdvProxy::dump_config() {
  ESP_LOGCONFIG(TAG, "BleAdvProxy '%s' (RW experiment 0.1.0)", sensor_name_->state.c_str());
  ESP_LOGCONFIG(TAG, "  Use Max TxPower: %s", use_max_tx_power_ ? "True" : "False");
  ESP_LOGCONFIG(TAG, "  RW.LIGHT on-demand mode: %s", rw_enabled_ ? "True" : "False");
  if (rw_enabled_) {
    ESP_LOGCONFIG(TAG, "  Interval units: %u (0.625ms), control: %lu ms, pairing: %lu ms",
                  unsigned(rw_interval_), (unsigned long) command_ms_, (unsigned long) pairing_ms_);
    ESP_LOGCONFIG(TAG, "  Scan response: %s", format_hex(scan_response_.data(), scan_response_.size()).c_str());
  }
}
void BleAdvProxy::on_setup_v0(float ign_duration, std::vector<float> ignored_cids,
                               std::vector<std::string> ignored_macs) {
  if (!bounded(ign_duration, 0, MAX_IGNORE_MS) || ignored_cids.size() > 256 || ignored_macs.size() > 256) {
    ESP_LOGW(TAG, "Invalid receive setup; keeping previous filters"); return;
  }
  dupe_ignore_duration_ = uint32_t(ign_duration);
  dupe_packets_.clear();
  ign_cids_.clear();
  for (float cid : ignored_cids) if (bounded(cid, 0, 65535) && std::floor(cid) == cid) ign_cids_.push_back(uint16_t(cid));
  ign_macs_ = std::move(ignored_macs);
  ESP_LOGI(TAG, "SETUP - %u Company IDs, %u MACs permanently ignored", unsigned(ign_cids_.size()), unsigned(ign_macs_.size()));
  setup_done_ = true;
}
void BleAdvProxy::on_advertise_v0(std::string raw, float duration) {
  on_advertise_v1(raw, duration / 3, 3, {raw}, float(dupe_ignore_duration_));
}
void BleAdvProxy::on_advertise_v1(std::string raw, float duration, float repeat,
                                  std::vector<std::string> ignored_advs, float ign_duration) {
  setup_done_ = true;
  BleAdvParam packet;
  if (!parse_packet(raw, packet) || !bounded(duration, 1, 5000) ||
      !bounded(repeat, 1, 255) || std::floor(repeat) != repeat ||
      !bounded(ign_duration, 0, MAX_IGNORE_MS) || ignored_advs.size() > 256) {
    ESP_LOGW(TAG, "Invalid advertising request rejected"); return;
  }
  if (state_ == State::FAULT || !get_parent()->is_active()) {
    ESP_LOGW(TAG, "Advertising unavailable (fault or BLE inactive)"); return;
  }
  unsigned count = unsigned(repeat);
  packet.rw_ = rw_enabled_ && rw_opcode(packet.buf_, packet.len_, packet.opcode_);
  if (packet.rw_) {
    // ONE uninterrupted session for each service call. Repeat is not used as
    // an advertising-loop count for recognized RW.LIGHT packets.
    count = 1;
    packet.duration_ = rw_pairing_opcode(packet.opcode_) ? pairing_ms_ : command_ms_;
    packet.interval_ = rw_interval_;
  } else {
    packet.duration_ = uint32_t(duration);
    // Preserve legacy timing for the usual 20–159 ms bursts, avoid uint8 wrap.
    packet.interval_ = uint16_t(std::clamp<uint32_t>(uint32_t(1.6f * packet.duration_), 32U, 0x4000U));
  }
  if (send_packets_.size() + count > MAX_TX_QUEUE || uint64_t(queued_ms_) + uint64_t(count) * packet.duration_ > MAX_QUEUED_MS) {
    ESP_LOGW(TAG, "Advertising queue full; entire request rejected");
    if (packet.rw_) report(packet, "rejected", "queue_full");
    return;
  }
  ESP_LOGD(TAG, "send adv - %s, duration %lums, repeat: %u (actual sessions: %u)", raw.c_str(),
           (unsigned long) packet.duration_, unsigned(repeat), count);
  for (unsigned i = 0; i < count; ++i) send_packets_.push_back(packet);
  queued_ms_ += count * packet.duration_;
  for (const auto &ignored : ignored_advs) {
    BleAdvParam item;
    if (!parse_packet(ignored, item)) continue;
    item.duration_ = millis() + uint32_t(ign_duration);
    check_add_dupe_packet(item);
  }
}

bool BleAdvProxy::check_add_dupe_packet(BleAdvParam packet) {
  auto i = std::find_if(dupe_packets_.begin(), dupe_packets_.end(), [&](const BleAdvParam &p) {
    return p.len_ <= packet.len_ && std::equal(p.buf_, p.buf_ + p.len_, packet.buf_);
  });
  if (i != dupe_packets_.end()) { i->duration_ = packet.duration_; return false; }
  if (dupe_packets_.size() >= MAX_DUPE_QUEUE) dupe_packets_.pop_front();
  dupe_packets_.push_back(packet);
  return true;
}
void BleAdvProxy::gap_scan_event_handler(const esp32_ble::BLEScanResult &sr) {
  // Upstream raw event contract: advertisement bytes only. Standard ESPHome
  // Bluetooth proxy separately forwards its own full reports/scan responses.
  if (!scan_result_lock_ || sr.adv_data_len < 5 || sr.adv_data_len > MAX_PACKET_LEN) return;
  if (xSemaphoreTake(scan_result_lock_, 0)) {
    if (recv_packets_.size() < MAX_RX_QUEUE) recv_packets_.push_back(sr);
    xSemaphoreGive(scan_result_lock_);
  }
}
void BleAdvProxy::process_rx() {
  uint32_t now = millis();
  dupe_packets_.remove_if([&](const BleAdvParam &p) { return due(now, p.duration_); });
  if (!scan_result_lock_) return;
  std::list<esp32_ble::BLEScanResult> received;
  if (!xSemaphoreTake(scan_result_lock_, 0)) return;
  if (!setup_done_ || !is_connected()) {
    recv_packets_.clear();
    xSemaphoreGive(scan_result_lock_);
    return;
  }
  auto end = recv_packets_.begin();
  for (size_t i = 0; i < MAX_RX_PER_LOOP && end != recv_packets_.end(); ++i) ++end;
  received.splice(received.end(), recv_packets_, recv_packets_.begin(), end);
  xSemaphoreGive(scan_result_lock_);
  for (auto &sr : received) {
    // Retain original filter calculation for compatibility with setup_svc_v0.
    uint16_t cid = uint16_t(sr.ble_adv[3]) << 8 | sr.ble_adv[2];
    auto mac = format_mac_address_pretty(sr.bda);
    if (std::find(ign_cids_.begin(), ign_cids_.end(), cid) != ign_cids_.end() ||
        std::find(ign_macs_.begin(), ign_macs_.end(), mac) != ign_macs_.end()) continue;
    BleAdvParam packet(sr.ble_adv, sr.adv_data_len, millis() + dupe_ignore_duration_);
    if (!check_add_dupe_packet(packet)) continue;
    auto raw = format_hex(packet.buf_, packet.len_);
    ESP_LOGD(TAG, "[%s] recv raw - %s", mac.c_str(), raw.c_str());
    fire_homeassistant_event(ADV_RECV_EVENT, {{"raw", raw}, {"orig", mac}});
  }
}

void BleAdvProxy::setup_max_tx_power() {
  if (max_tx_power_setup_done_ || !use_max_tx_power_) return;
  // Target: classic ESP32 (P9), only ADV power; never change connection power.
  esp_err_t err = esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, ESP_PWR_LVL_P9);
  auto actual = esp_ble_tx_power_get(ESP_BLE_PWR_TYPE_ADV);
  ESP_LOGI(TAG, "ADV TX power request result=%d, actual enum=%d (not dBm)", int(err), int(actual));
  max_tx_power_setup_done_ = true;  // once per BLE stack activation
}
void BleAdvProxy::wait(State state, uint32_t ms) { state_ = state; deadline_ = millis() + ms; }
void BleAdvProxy::report(const BleAdvParam &packet, const char *status, const std::string &reason) {
  if (!packet.rw_) return;
  ESP_LOGI(TAG, "RW.LIGHT TX %s opcode=%02X duration=%lums%s%s", status, unsigned(packet.opcode_),
           (unsigned long) packet.duration_, reason.empty() ? "" : " reason=", reason.c_str());
  if (is_connected()) fire_homeassistant_event(TX_EVENT, {{"raw", format_hex(packet.buf_, packet.len_)},
      {"status", status}, {"reason", reason}, {"duration_ms", std::to_string(packet.duration_)}});
}
void BleAdvProxy::begin() {
  if (send_packets_.empty()) return;
  auto &packet = send_packets_.front();
  cancelled_ = failed_ = latch_fault_ = false;
  recovery_attempts_ = 0;
  error_.clear();
  setup_max_tx_power();
  wait(State::WAIT_DATA, GAP_TIMEOUT_MS);
  if (esp_ble_gap_config_adv_data_raw(packet.buf_, packet.len_) != ESP_OK) fail_before_start("adv_data_request_failed", false);
}
void BleAdvProxy::start_radio() {
  if (cancelled_) { fail_before_start("api_disconnected", false); return; }
  auto &packet = send_packets_.front();
  adv_params_.adv_int_min = adv_params_.adv_int_max = packet.interval_;
  wait(State::WAIT_START, GAP_TIMEOUT_MS);
  if (esp_ble_gap_start_advertising(&adv_params_) != ESP_OK) fail_before_start("adv_start_request_failed", false);
}
void BleAdvProxy::stop_radio(bool recovery) {
  if (recovery) ++recovery_attempts_;
  wait(recovery ? State::RECOVERY_STOP : State::WAIT_STOP, GAP_TIMEOUT_MS);
  if (esp_ble_gap_stop_advertising() != ESP_OK) {
    if (recovery) retry_recovery();
    else recover("adv_stop_request_failed");
  }
}
void BleAdvProxy::retry_recovery() {
  if (recovery_attempts_ >= MAX_STOP_ATTEMPTS) fault("advertising_stop_unconfirmed; restart proxy to recover");
  else wait(State::RECOVERY_DELAY, 150);
}
void BleAdvProxy::recover(const char *reason) {
  failed_ = latch_fault_ = true;
  error_ = reason;
  ESP_LOGW(TAG, "%s; attempting bounded advertising-only stop recovery", reason);
  recovery_attempts_ = 0;
  wait(State::RECOVERY_DELAY, 1);
}
void BleAdvProxy::clear_scan() {
  if (!scan_dirty_) { finish(); return; }
  wait(State::WAIT_CLEAR, GAP_TIMEOUT_MS);
  // ESP-IDF 5.5.6 supports a zero-length scan-response clearing operation.
  if (esp_ble_gap_config_scan_rsp_data_raw(nullptr, 0) != ESP_OK) fault("scan_response_clear_request_failed");
}
void BleAdvProxy::fail_before_start(const char *reason, bool latch) {
  failed_ = true;
  latch_fault_ |= latch;
  error_ = reason;
  ESP_LOGW(TAG, "%s", reason);
  clear_scan();
}
void BleAdvProxy::finish() {
  if (!send_packets_.empty()) {
    auto &packet = send_packets_.front();
    report(packet, failed_ || cancelled_ ? "failed" : "gap_complete", error_);
    queued_ms_ -= packet.duration_;
    send_packets_.pop_front();
  }
  if (latch_fault_) {
    ESP_LOGE(TAG, "Advertising paused after ambiguous GAP result; restart proxy to recover. Scanning/GATT untouched.");
    send_packets_.clear(); queued_ms_ = 0; state_ = State::FAULT;
  } else state_ = State::IDLE;
}
void BleAdvProxy::fault(const char *reason) {
  ESP_LOGE(TAG, "%s; raw advertising halted. Normal scanning/GATT untouched.", reason);
  if (!send_packets_.empty()) report(send_packets_.front(), "failed", reason);
  send_packets_.clear(); queued_ms_ = 0; state_ = State::FAULT;
}
void BleAdvProxy::gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param) {
  if (!param || send_packets_.empty()) return;
  switch (event) {
    case ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT:
      if (state_ != State::WAIT_DATA) return;
      if (param->adv_data_raw_cmpl.status != ESP_BT_STATUS_SUCCESS) { fail_before_start("adv_data_complete_failed", false); return; }
      if (cancelled_) { fail_before_start("api_disconnected", false); return; }
      if (!send_packets_.front().rw_) { start_radio(); return; }
      // Set dirty before submitting, and clear even after a failed completion.
      scan_dirty_ = true;
      wait(State::WAIT_SCAN, GAP_TIMEOUT_MS);
      if (esp_ble_gap_config_scan_rsp_data_raw(scan_response_.data(), scan_response_.size()) != ESP_OK)
        fail_before_start("scan_response_request_failed", false);
      break;
    case ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT:
      if (state_ == State::WAIT_SCAN) {
        if (param->scan_rsp_data_raw_cmpl.status != ESP_BT_STATUS_SUCCESS) fail_before_start("scan_response_complete_failed", false);
        else start_radio();
      } else if (state_ == State::WAIT_CLEAR) {
        if (param->scan_rsp_data_raw_cmpl.status != ESP_BT_STATUS_SUCCESS) fault("scan_response_clear_complete_failed");
        else { scan_dirty_ = false; finish(); }
      }
      break;
    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
      if (state_ != State::WAIT_START) return;
      if (param->adv_start_cmpl.status != ESP_BT_STATUS_SUCCESS) { recover("adv_start_complete_failed"); return; }
      // The airtime starts when GAP acknowledges START, not at API dispatch.
      wait(State::ACTIVE, cancelled_ ? 0 : send_packets_.front().duration_);
      if (send_packets_.front().rw_) ESP_LOGI(TAG, "RW.LIGHT advertising START acknowledged");
      break;
    case ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT:
      if (state_ != State::WAIT_STOP && state_ != State::RECOVERY_STOP && state_ != State::RECOVERY_DELAY) return;
      if (param->adv_stop_cmpl.status != ESP_BT_STATUS_SUCCESS) {
        if (state_ == State::WAIT_STOP) recover("adv_stop_complete_failed");
        else retry_recovery();
        return;
      }
      if (send_packets_.front().rw_) ESP_LOGI(TAG, "RW.LIGHT advertising STOP acknowledged");
      clear_scan();
      break;
    default: break;  // Never handle/alter scanning, GATT or security events.
  }
}
void BleAdvProxy::process_tx() {
  if (state_ == State::IDLE) { if (is_connected()) begin(); return; }
  if (state_ == State::FAULT || !due(millis(), deadline_)) return;
  switch (state_) {
    case State::ACTIVE: stop_radio(false); break;
    case State::WAIT_DATA: fail_before_start("adv_data_timeout", true); break;
    // A delayed scan-response completion cannot be distinguished from a clear
    // completion (same event type). Never reuse that ambiguous advertiser.
    case State::WAIT_SCAN: fault("scan_response_timeout before advertising start"); break;
    case State::WAIT_START: recover("adv_start_timeout"); break;
    case State::WAIT_STOP: recover("adv_stop_timeout"); break;
    case State::RECOVERY_DELAY: stop_radio(true); break;
    case State::RECOVERY_STOP: retry_recovery(); break;
    case State::WAIT_CLEAR: fault("scan_response_clear_timeout"); break;
    default: break;
  }
}
void BleAdvProxy::reset_session() {
  send_packets_.clear(); queued_ms_ = 0;
  state_ = State::IDLE; scan_dirty_ = false; setup_done_ = false;
  max_tx_power_setup_done_ = false;
  dupe_packets_.clear();
}
void BleAdvProxy::loop() {
  if (!get_parent()->is_active()) {
    if (was_active_) reset_session();
    was_active_ = false;
    return;
  }
  was_active_ = true;
  if (!is_connected() && setup_done_) {
    setup_done_ = false;
    ESP_LOGI(TAG, "HA connection lost; cancelling queued advertising");
    if (state_ == State::IDLE || state_ == State::FAULT) { send_packets_.clear(); queued_ms_ = 0; }
    else if (!send_packets_.empty()) {
      auto next = send_packets_.begin(); ++next;
      send_packets_.erase(next, send_packets_.end());
      queued_ms_ = send_packets_.front().duration_;
      cancelled_ = true; failed_ = true; error_ = "api_disconnected";
      if (state_ == State::ACTIVE) deadline_ = millis();
    }
  }
  // TX scheduling first, then bounded extra raw reception. Normal ESPHome
  // scanner/proxy/GATT callbacks are registered independently and unaffected.
  process_tx();
  process_rx();
}
}  // namespace esphome::ble_adv_proxy
