#include "ble_adv_proxy.h"
#include "rw_packet.h"
#include "fixtures.h"
#include <cassert>
#include <iostream>
#include <stdexcept>
using namespace esphome::ble_adv_proxy;
uint32_t clock_ms=1000;
bool connected=true;
std::vector<std::pair<std::string,std::map<std::string,std::string>>> events;
std::vector<std::string> registered, calls;
int stop_failures=0, data_failures=0, scan_failures=0, start_failures=0;
std::vector<uint8_t> rsp;
uint16_t interval=0;
std::vector<uint8_t> fromhex(const std::string &s){std::vector<uint8_t> b;for(size_t i=0;i<s.size();i+=2)b.push_back(std::stoi(s.substr(i,2),nullptr,16));return b;}
esp_err_t esp_ble_gap_config_adv_data_raw(uint8_t*,uint32_t){calls.push_back("data");if(data_failures){--data_failures;return ESP_FAIL;}return ESP_OK;}
esp_err_t esp_ble_gap_config_scan_rsp_data_raw(uint8_t*p,uint32_t n){calls.push_back(n?"scan":"clear");rsp.clear();if(n)rsp.assign(p,p+n);if(scan_failures){--scan_failures;return ESP_FAIL;}return ESP_OK;}
esp_err_t esp_ble_gap_start_advertising(esp_ble_adv_params_t*p){calls.push_back("start");interval=p->adv_int_min;assert(p->adv_type==ADV_TYPE_IND);if(start_failures){--start_failures;return ESP_FAIL;}return ESP_OK;}
esp_err_t esp_ble_gap_stop_advertising(){calls.push_back("stop");if(stop_failures){--stop_failures;return ESP_FAIL;}return ESP_OK;}
struct Proxy:BleAdvProxy{
 using BleAdvProxy::State;using BleAdvProxy::state_;using BleAdvProxy::send_packets_;using BleAdvProxy::queued_ms_;using BleAdvProxy::scan_dirty_;using BleAdvProxy::deadline_;using BleAdvProxy::recv_packets_;using BleAdvProxy::dupe_packets_;
 esphome::esp32_ble::ESP32BLE parent;esphome::text_sensor::TextSensor sensor;
 Proxy(bool enabled=true){clock_ms=1000;connected=true;calls.clear();events.clear();registered.clear();rsp.clear();stop_failures=data_failures=scan_failures=start_failures=0;set_parent(&parent);set_sensor_name(&sensor,"test");set_rw_light(enabled,"RWBCLIGHT",30,750,2000);setup();loop();}
 void req(const std::string& raw,float repeat=9,float duration=30){on_advertise_v1(raw,duration,repeat,{},0);}
 void ack(esp_gap_ble_cb_event_t type,int status=0){esp_ble_gap_cb_param_t p{};p.adv_start_cmpl.status=status;gap_event_handler(type,&p);}
 void step(uint32_t ms){clock_ms+=ms;loop();}
 void to_active(bool rw=true){loop();assert(calls.back()=="data");ack(ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT);if(rw){assert(calls.back()=="scan");ack(ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT);}assert(calls.back()=="start");ack(ESP_GAP_BLE_ADV_START_COMPLETE_EVT);assert(state_==State::ACTIVE);}
 void complete(bool rw=true){ack(ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT);if(rw){assert(calls.back()=="clear");ack(ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT);}assert(state_==State::IDLE);}
};
const std::string on=fixtures[0].first, pair=fixtures[4].first, other="0201060BFFFFFF5257544553543031";
int main(){
 int tests=0;
 for(auto [s,op]:fixtures){auto b=fromhex(s);uint8_t v=0;assert(rw_opcode(b.data(),b.size(),v)&&v==op);b.back()^=1;assert(!rw_opcode(b.data(),b.size(),v));}++tests;
 {Proxy p;assert(registered==std::vector<std::string>({"setup_svc_v0","adv_svc","adv_svc_v1"}));p.req(on);assert(p.send_packets_.size()==1&&p.queued_ms_==750);p.to_active();assert(interval==48);assert(rsp==fromhex("0a09525742434c49474854"));p.step(749);assert(calls.back()=="start");p.step(1);assert(calls.back()=="stop");p.complete();assert(rsp.empty()&&events.back().second.at("status")=="gap_complete"&&p.queued_ms_==0);++tests;}
 {Proxy p;p.req(pair,67);assert(p.queued_ms_==2000&&p.send_packets_.size()==1);p.to_active();p.step(1999);assert(p.state_==Proxy::State::ACTIVE);p.step(1);p.complete();++tests;}
 {Proxy p;p.req(other,3,30);assert(p.send_packets_.size()==3&&p.queued_ms_==90);for(int i=0;i<3;i++){p.to_active(false);p.step(30);p.complete(false);}assert(events.empty()&&std::count(calls.begin(),calls.end(),"scan")==0);++tests;}
 {Proxy p(false);p.req(on);assert(p.send_packets_.size()==9);p.to_active(false);p.step(30);p.complete(false);assert(rsp.empty());++tests;}
 {Proxy p;p.req(on);p.req(other,1);p.to_active();p.step(750);p.complete();p.to_active(false);assert(rsp.empty());p.step(30);p.complete(false);++tests;}
 {Proxy p;p.req(on);p.loop();assert(calls==std::vector<std::string>({"data"}));p.ack(UNRELATED);assert(calls.size()==1);p.step(1500);assert(p.state_==Proxy::State::FAULT);p.ack(ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT);p.req(on);assert(p.send_packets_.empty());++tests;}
 {Proxy p;p.req(on);p.loop();p.ack(ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT);p.step(1500);assert(p.state_==Proxy::State::FAULT&&std::count(calls.begin(),calls.end(),"start")==0);++tests;}
 {Proxy p;p.req(on);p.loop();p.ack(ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT);p.ack(ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT);p.step(1500);p.step(1);assert(calls.back()=="stop");p.ack(ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT);assert(calls.back()=="clear");p.ack(ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT);assert(p.state_==Proxy::State::FAULT&&events.back().second.at("status")=="failed");++tests;}
 {Proxy p;p.req(on);p.to_active();stop_failures=4;p.step(750);p.step(1);p.step(150);p.step(150);assert(p.state_==Proxy::State::FAULT&&std::count(calls.begin(),calls.end(),"stop")==4);++tests;}
 {Proxy p;p.req(on);p.to_active();p.step(750);p.ack(ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT);p.step(1500);assert(p.state_==Proxy::State::FAULT);p.req(other);assert(p.send_packets_.empty());++tests;}
 {Proxy p;p.req(on);p.req(pair);p.to_active();connected=false;p.step(10);assert(p.send_packets_.size()==1&&calls.back()=="stop");p.complete();assert(p.send_packets_.empty());++tests;}
 {Proxy p;p.req("x");p.req(on,0);p.req(on,256);p.req(on,1,1e9);p.req(on,1.5);assert(p.send_packets_.empty());for(int i=0;i<30;i++)p.req(pair);assert(p.send_packets_.size()==15&&p.queued_ms_==30000);++tests;}
 {Proxy p;p.req(on);p.loop();p.ack(ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT,1);assert(p.state_==Proxy::State::IDLE&&p.send_packets_.empty());++tests;}
 {Proxy p;p.req(on);p.loop();p.ack(ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT);p.ack(ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT,1);assert(calls.back()=="clear");p.ack(ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT);assert(p.state_==Proxy::State::IDLE&&rsp.empty());++tests;}
 {Proxy p;p.req(on);p.to_active();p.parent.active=false;p.loop();assert(p.state_==Proxy::State::IDLE&&p.send_packets_.empty());p.parent.active=true;p.loop();p.req(on);p.to_active();++tests;}
 {Proxy p;p.on_setup_v0(1500,{},{});esphome::esp32_ble::BLEScanResult s{};auto b=fromhex(other);s.adv_data_len=b.size();std::copy(b.begin(),b.end(),s.ble_adv);for(int i=0;i<400;i++)p.gap_scan_event_handler(s);assert(p.recv_packets_.size()==128);for(int i=0;i<8;i++)p.loop();assert(p.recv_packets_.empty()&&events.size()==1&&events[0].first=="esphome.ble_adv.raw_adv");p.step(1501);p.gap_scan_event_handler(s);p.loop();assert(events.size()==2);++tests;}
 {Proxy p;p.on_advertise_v0(other,90);assert(p.send_packets_.size()==3&&p.queued_ms_==90);++tests;}
 {Proxy p;p.req(on);clock_ms=UINT32_MAX-400;p.to_active();p.step(749);assert(p.state_==Proxy::State::ACTIVE);p.step(1);p.complete();++tests;}
 std::cout<<tests<<" host tests passed (including 24 generated valid/corrupted packet pairs)\n";
}
