#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <array>
#include <cstdio>
#include <utility>
#include <algorithm>
extern uint32_t clock_ms;
extern bool connected;
extern std::vector<std::pair<std::string,std::map<std::string,std::string>>> events;
extern std::vector<std::string> registered;
namespace esphome {
inline uint32_t millis(){return clock_ms;}
struct Component {virtual ~Component()=default; virtual void setup(){} virtual void loop(){} virtual void dump_config(){} };
template<class T> struct Parented {T *parent{}; T *get_parent(){return parent;} void set_parent(T *p){parent=p;}};
inline std::string format_hex(const uint8_t *p,size_t n){std::string s;char b[3];for(size_t i=0;i<n;++i){std::snprintf(b,3,"%02x",p[i]);s+=b;}return s;}
inline std::string format_mac_address_pretty(const uint8_t *){return "11:22:33:44:55:66";}
struct AppMock {std::string get_name(){return "test";}}; inline AppMock App;
namespace esp32_ble {struct ESP32BLE {bool active=true;bool is_active(){return active;}};struct BLEScanResult{uint8_t bda[6]{};uint8_t ble_adv[62]{};uint8_t adv_data_len{};};}
namespace api {struct CustomAPIDevice{template<typename T,typename...Ts>void register_service(void(T::*)(Ts...),const std::string& n,const std::array<std::string,sizeof...(Ts)>&){registered.push_back(n);}bool is_connected(){return connected;}void fire_homeassistant_event(const std::string &n,const std::map<std::string,std::string>& d){events.emplace_back(n,d);}};}
namespace text_sensor {struct TextSensor{std::string state;void publish_state(const std::string &s){state=s;}};}
}
#define ESP_LOGE(...) do{}while(0)
#define ESP_LOGW(...) do{}while(0)
#define ESP_LOGI(...) do{}while(0)
#define ESP_LOGD(...) do{}while(0)
#define ESP_LOGCONFIG(...) do{}while(0)
