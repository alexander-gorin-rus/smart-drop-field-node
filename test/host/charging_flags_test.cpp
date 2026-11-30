#include "chargingFlags.h"
#include "nodeProtocol.h"
#include "loraTx.h"
#include <cassert>
#include <cstring>
#include <iostream>
using namespace charging;
Reading reading(State state, Source source, Diagnostic diagnostic, bool known=false, bool present=false) {
  Reading r; r.state=state; r.source=source; r.diagnostic=diagnostic;
  r.usbKnown=known; r.usbPresent=present; return r;
}
void roundTrip(const Reading& input, uint32_t expected) {
  uint32_t flags=UINT32_MAX;
  assert(encodeFlags(input,flags) && flags==expected);
  const auto decoded=decodeFlags(flags);
  assert(decoded.status==DecodeStatus::VALID);
  const auto& out=decoded.reading;
  assert(out.state==input.state && out.source==input.source && out.diagnostic==input.diagnostic);
  assert(out.usbKnown==input.usbKnown && out.usbPresent==input.usbPresent);
}
void invalid(uint32_t flags) {
  const auto decoded=decodeFlags(flags);
  assert(decoded.status==DecodeStatus::INVALID);
  assert(decoded.reading.state==State::UNKNOWN && !decoded.reading.usbKnown && !decoded.reading.usbPresent);
}
int main() {
  static_assert(FLAGS_SCHEMA_VERSION==1,"schema changed");
  Monitor production;
  roundTrip(production.poll(0),257);
  roundTrip(reading(State::UNKNOWN,Source::GPIO,Diagnostic::INDETERMINATE),785);
  roundTrip(reading(State::USB_DISCONNECTED,Source::GPIO,Diagnostic::NONE,true,false),83);
  roundTrip(reading(State::CHARGING,Source::GPIO,Diagnostic::NONE,true,true),213);
  roundTrip(reading(State::CHARGE_COMPLETE,Source::GPIO,Diagnostic::NONE,true,true),215);
  roundTrip(reading(State::FAULT,Source::GPIO,Diagnostic::CONTRADICTORY,true,false),1113);
  roundTrip(reading(State::CHARGING,Source::TEST,Diagnostic::NONE),37);
  // Every documented diagnostic has an independent golden wire vector.
  const uint32_t diagnosticGolden[]={17,273,529,785,1041,1297};
  for (unsigned d=0;d<6;++d)
    roundTrip(reading(State::UNKNOWN,Source::GPIO,static_cast<Diagnostic>(d)),diagnosticGolden[d]);
  for (uint32_t flags=1;flags<=4095;flags+=2) {
    const auto decoded=decodeFlags(flags);
    if (decoded.status==DecodeStatus::VALID) {
      uint32_t encoded=0;
      assert(encodeFlags(decoded.reading,encoded) && encoded==flags);
    } else assert(decoded.reading.state==State::UNKNOWN);
  }
  assert(decodeFlags(0).status==DecodeStatus::ABSENT);
  assert(decodeFlags(UINT32_MAX,false).status==DecodeStatus::ABSENT);
  assert(!decodeFlags(0).reading.usbKnown && !decodeFlags(0).reading.usbPresent);
  for (unsigned state=5;state<8;++state) invalid(17u|(state<<1));
  invalid(1u|(3u<<4));
  for (unsigned diagnostic=6;diagnostic<16;++diagnostic) invalid(17u|(diagnostic<<8));
  for (unsigned bit=12;bit<32;++bit) invalid(257u|(1u<<bit));
  for (unsigned bit=1;bit<32;++bit) invalid(1u<<bit); // Missing extension marker.
  invalid(145); // Present USB without known USB.
  invalid(19); // Disconnected without evidence of USB absence.
  invalid(85); // Charging while known USB absent.
  invalid(5); // UNAVAILABLE cannot claim CHARGING.
  uint32_t unchanged=12345;
  auto bad=reading(static_cast<State>(255),Source::GPIO,Diagnostic::NONE);
  assert(!encodeFlags(bad,unchanged) && unchanged==12345);
  bad=reading(State::UNKNOWN,static_cast<Source>(255),Diagnostic::NONE);
  assert(!encodeFlags(bad,unchanged) && unchanged==12345);
  bad=reading(State::UNKNOWN,Source::GPIO,static_cast<Diagnostic>(255));
  assert(!encodeFlags(bad,unchanged) && unchanged==12345);

  char packet[160]; uint32_t flags=0;
  assert(encodeFlags(production.poll(1),flags));
  assert(buildSdcpPacket(packet,sizeof(packet),"SD-TEST-0001",1,13,1,50,2000,3900,23.5,60,flags));
  const std::string frozen=packet;
  assert(frozen=="V2;M0;NSD-TEST-0001;I1;Q13;C1;S50;T235;H600;B3900;F257;R2000");
  unsigned attempts=0;
  Reading live=production.latest();
  assert(!runLoRaAttempts(3,[&](unsigned attempt) {
    ++attempts;
    // Source changes after first send must not change any byte of the built M0.
    live=reading(State::CHARGE_COMPLETE,Source::GPIO,Diagnostic::NONE,true,true);
    assert(std::string(packet)==frozen && attempt==attempts);
    return LoraTxResult::Complete;
  },[](){return false;},[](){}));
  assert(attempts==3);
  assert(encodeFlags(live,flags));
  char next[160];
  assert(buildSdcpPacket(next,sizeof(next),"SD-TEST-0001",1,13,2,50,2000,3900,23.5,60,flags));
  assert(std::string(next).find(";C2;")!=std::string::npos && std::string(next).find(";F215;")!=std::string::npos);
  // Legacy caller still obtains byte-identical F0.
  assert(buildSdcpPacket(packet,sizeof(packet),"SD-TEST-0001",1,13,1,50,2000,3900,23.5,60));
  assert(std::string(packet).find(";F0;")!=std::string::npos);
  // Exact 159-byte payload accepted, 160 rejected even with a larger buffer.
  char large[256];
  assert(buildSdcpPacket(large,sizeof(large),"x",255,UINT32_MAX,UINT32_MAX,100,4095,65535,-40,100,UINT32_MAX));
  const size_t overhead=strlen(large)-1;
  const std::string network(159-overhead,'x');
  assert(buildSdcpPacket(packet,sizeof(packet),network.c_str(),255,UINT32_MAX,UINT32_MAX,100,4095,65535,-40,100,UINT32_MAX));
  assert(strlen(packet)==159);
  assert(!buildSdcpPacket(packet,159,network.c_str(),255,UINT32_MAX,UINT32_MAX,100,4095,65535,-40,100,UINT32_MAX));
  assert(!buildSdcpPacket(large,sizeof(large),(network+"x").c_str(),255,UINT32_MAX,UINT32_MAX,100,4095,65535,-40,100,UINT32_MAX));
  assert(buildSdcpPacket(packet,sizeof(packet),"SD-TEST-0001",255,UINT32_MAX,UINT32_MAX,100,4095,65535,-40,100,flags));
  std::cout<<"Charging flags v1 and M0 tests passed\n";
}
