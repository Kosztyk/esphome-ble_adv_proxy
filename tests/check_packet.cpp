#include "rw_packet.h"
#include <iostream>
#include <string>
#include <vector>
using namespace esphome::ble_adv_proxy;
int main(){std::string s;while(std::cin>>s){std::vector<uint8_t>b;for(size_t i=0;i<s.size();i+=2)b.push_back(std::stoi(s.substr(i,2),nullptr,16));uint8_t op=0;if(rw_opcode(b.data(),b.size(),op))std::cout<<unsigned(op)<<'\n';else std::cout<<"invalid\n";}}
