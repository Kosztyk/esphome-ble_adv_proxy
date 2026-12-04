#pragma once
#include "esphome/core/component.h"
#include "esphome/components/esp32_ble/ble.h"
#include "esphome/components/api/custom_api_device.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include <freertos/semphr.h>
#include <esp_gap_ble_api.h>
#include <list>
#include <vector>
#include <string>
#include <cstdint>

namespace esphome::ble_adv_proxy {
static constexpr size_t MAX_PACKET_LEN = 31;
struct BleAdvParam {
  BleAdvParam() = default;
  BleAdvParam(const uint8_t *buf, size_t len, uint32_t duration);
  uint32_t duration_{0};
  uint8_t buf_[MAX_PACKET_LEN]{};
  size_t len_{0};
  uint16_t interval_{0x20};
  bool rw_{false};
  uint8_t opcode_{0};
};

class BleAdvProxy : public Component, public Parented<esp32_ble::ESP32BLE>, public api::CustomAPIDevice {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  void gap_scan_event_handler(const esp32_ble::BLEScanResult &sr);
  void gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param);
  void set_use_max_tx_power(bool value) { use_max_tx_power_ = value; }
  void set_sensor_name(text_sensor::TextSensor *sens, const std::string &name) {
    sensor_name_ = sens; sensor_name_->state = name;
  }
  void set_rw_light(bool enabled, const std::string &name, uint32_t interval,
                    uint32_t command, uint32_t pairing);
  void on_setup_v0(float ign_duration, std::vector<float> ignored_cids, std::vector<std::string> ignored_macs);
  void on_advertise_v0(std::string raw, float duration);
  void on_advertise_v1(std::string raw, float duration, float repeat,
                       std::vector<std::string> ignored_advs, float ign_duration);
 protected:
  enum class State { IDLE, WAIT_DATA, WAIT_SCAN, WAIT_START, ACTIVE, WAIT_STOP,
                     WAIT_CLEAR, RECOVERY_STOP, RECOVERY_DELAY, FAULT };
  State state_{State::IDLE};
  uint32_t deadline_{0};
  bool scan_dirty_{false};
  bool was_active_{false};
  bool cancelled_{false};
  bool failed_{false};
  bool latch_fault_{false};
  unsigned recovery_attempts_{0};
  std::string error_;
  std::list<BleAdvParam> send_packets_;
  uint32_t queued_ms_{0};
  esp_ble_adv_params_t adv_params_ = {
    .adv_int_min = 0x20, .adv_int_max = 0x20, .adv_type = ADV_TYPE_IND,
    .own_addr_type = BLE_ADDR_TYPE_PUBLIC, .peer_addr = {0},
    .peer_addr_type = BLE_ADDR_TYPE_PUBLIC, .channel_map = ADV_CHNL_ALL,
    .adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY,
  };
  bool rw_enabled_{false};
  uint16_t rw_interval_{48};
  uint32_t command_ms_{750}, pairing_ms_{2000};
  std::vector<uint8_t> scan_response_;
  bool use_max_tx_power_{false}, max_tx_power_setup_done_{false};
  void setup_max_tx_power();
  void begin();
  void start_radio();
  void stop_radio(bool recovery);
  void recover(const char *reason);
  void retry_recovery();
  void clear_scan();
  void finish();
  void fail_before_start(const char *reason, bool latch);
  void fault(const char *reason);
  void wait(State state, uint32_t ms);
  void report(const BleAdvParam &packet, const char *status, const std::string &reason);
  void process_tx();
  void process_rx();
  void reset_session();
  bool check_add_dupe_packet(BleAdvParam packet);
  SemaphoreHandle_t scan_result_lock_{nullptr};
  uint32_t dupe_ignore_duration_{20000};
  std::list<esp32_ble::BLEScanResult> recv_packets_;
  std::list<BleAdvParam> dupe_packets_;
  std::vector<std::string> ign_macs_;
  std::vector<uint16_t> ign_cids_;
  bool setup_done_{false};
  text_sensor::TextSensor *sensor_name_{nullptr};
};
}  // namespace esphome::ble_adv_proxy
