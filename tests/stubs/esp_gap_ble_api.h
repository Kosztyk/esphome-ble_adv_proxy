#pragma once
#include "esp_err.h"
#include <cstdint>
constexpr int ADV_TYPE_IND=0,BLE_ADDR_TYPE_PUBLIC=0,ADV_CHNL_ALL=7,ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY=0;
constexpr int ESP_BT_STATUS_SUCCESS=0;
struct esp_ble_adv_params_t{uint16_t adv_int_min;uint16_t adv_int_max;int adv_type;int own_addr_type;uint8_t peer_addr[6];int peer_addr_type;int channel_map;int adv_filter_policy;};
enum esp_gap_ble_cb_event_t{ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT,ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT,ESP_GAP_BLE_ADV_START_COMPLETE_EVT,ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT,UNRELATED};
union esp_ble_gap_cb_param_t{struct{int status;}adv_data_raw_cmpl,scan_rsp_data_raw_cmpl,adv_start_cmpl,adv_stop_cmpl;};
esp_err_t esp_ble_gap_config_adv_data_raw(uint8_t*,uint32_t);
esp_err_t esp_ble_gap_config_scan_rsp_data_raw(uint8_t*,uint32_t);
esp_err_t esp_ble_gap_start_advertising(esp_ble_adv_params_t*);
esp_err_t esp_ble_gap_stop_advertising();
