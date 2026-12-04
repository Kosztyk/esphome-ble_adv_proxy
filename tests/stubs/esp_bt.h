#pragma once
#include "esp_err.h"
constexpr int ESP_BLE_PWR_TYPE_ADV=0, ESP_PWR_LVL_P9=9;
inline esp_err_t esp_ble_tx_power_set(int,int){return ESP_OK;}
inline int esp_ble_tx_power_get(int){return ESP_PWR_LVL_P9;}
