#include "nodeProtocol.h"
#include <cassert>
#include <iostream>
int main() {
 SessionState s; unsigned random=10;
 auto rng=[&](){return ++random;};
 initializeSession(s,false,rng); assert(s.sessionId==11 && s.packetCounter==1);
 assert(reserveCounter(s)==1); initializeSession(s,true,rng);
 assert(s.sessionId==11 && reserveCounter(s)==2);
 initializeSession(s,false,rng); assert(s.sessionId==12 && s.packetCounter==1);
 s.packetCounter^=1; initializeSession(s,true,rng); assert(s.sessionId==13);
 auto ack=[](const std::string& a){return parseSdcpAck(a,"SD-TEST-0001",1,13,1).confirmed;};
 const std::string a="V2;M4;NSD-TEST-0001;I1;Q13;C1"; assert(ack(a));
 for(const auto& bad:{"V2;M4;NSD-TEST-0001;I1;Q14;C1","V2;M4;Nother;I1;Q13;C1","V2;M4;NSD-TEST-0001;I2;Q13;C1","V2;M4;NSD-TEST-0001;I1;Q13;C2"}) assert(!ack(bad));
 for(const auto& tail:{";Q13",";X0",";",";C4294967296"}) assert(!ack(a+tail));
 char b[160], retry[160];
 assert(buildSdcpPacket(b,sizeof(b),"SD-TEST-0001",1,13,1,50,2000,3900,23.5,60));
 std::cout<<b<<'\n'<<a<<'\n';
 assert(buildSdcpPacket(retry,sizeof(retry),"SD-TEST-0001",1,13,1,50,2000,3900,23.5,60)); assert(std::string(b)==retry);
 assert(buildSdcpPacket(b,sizeof(b),"SD-TEST-0001",255,UINT32_MAX,UINT32_MAX,100,4095,65535,-40,100));
 assert(!buildSdcpPacket(b,8,"SD-TEST-0001",1,13,1,0,0,0,NAN,NAN));
 assert(buildSdcpPacket(b,sizeof(b),"SD-TEST-0001",1,13,1,0,0,0,NAN,NAN)); assert(std::string(b).find(";T")==std::string::npos && std::string(b).find(";H")==std::string::npos);
}
