#include "chargingTestSource.h"
#include <cassert>
#include <iostream>
using namespace charging;
Signal signal(int value) { return {value >= 0, value == 1}; }
Signals signals(int u, int c, int b) { return {signal(u), signal(c), signal(b)}; }
int calls = 0;
bool reader(void*, int, bool& level) { ++calls; level = false; return true; }
bool unreadable(void*, int, bool&) { ++calls; return false; }
int main() {
  // Exhaustive 3-valued table: unknown, inactive, active for each input.
  for (int u=-1;u<=1;++u) for (int c=-1;c<=1;++c) for (int b=-1;b<=1;++b) {
    const auto r = determine(signals(u,c,b));
    State expected = State::UNKNOWN;
    Diagnostic diagnostic = Diagnostic::INDETERMINATE;
    if ((c==1 && b==1) || (u==0 && (c==1 || b==1))) {
      expected=State::FAULT; diagnostic=Diagnostic::CONTRADICTORY;
    } else if (c>=0 && b>=0) {
      if (u==0) expected=State::USB_DISCONNECTED;
      else if (c==1) expected=State::CHARGING;
      else if (b==1) expected=State::CHARGE_COMPLETE;
      if (expected!=State::UNKNOWN) diagnostic=Diagnostic::NONE;
    }
    assert(r.state==expected && r.diagnostic==diagnostic);
    assert(r.usbKnown==(u>=0) && r.usbPresent==(u==1));
  }
  for (bool polarity : {false,true}) for (bool level : {false,true}) {
    const auto s=normalize(true,level,polarity);
    assert(s.known && s.active==(level==polarity));
    assert(!normalize(false,level,polarity).active);
  }
  Monitor unavailable(Config{},reader);
  auto r=unavailable.poll(0);
  assert(calls==0 && r.state==State::UNKNOWN && r.diagnostic==Diagnostic::NOT_INSTALLED);
  Config invalid; invalid.source=Source::GPIO;
  Monitor bad(invalid,reader);
  assert(bad.poll(0).diagnostic==Diagnostic::CONFIG_ERROR && calls==0);
  Config gpio; gpio.source=Source::GPIO; gpio.chrg={100,false}; gpio.stdby={101,true};
  Monitor pins(gpio,reader);
  assert(pins.poll(0).diagnostic==Diagnostic::UNSTABLE);
  r=pins.poll(50);
  assert(r.state==State::CHARGING && !r.usbKnown && calls==4);
  Monitor missing(gpio,unreadable);
  missing.poll(0);
  assert(missing.poll(50).diagnostic==Diagnostic::INDETERMINATE);
  assert(calls==8);
  gpio.stdby.pin=100;
  Monitor duplicate(gpio,reader);
  assert(duplicate.poll(0).diagnostic==Diagnostic::CONFIG_ERROR && calls==8);
  Config forbidden; forbidden.source=Source::TEST;
  Monitor noInjection(forbidden);
  assert(noInjection.poll(0).diagnostic==Diagnostic::CONFIG_ERROR);
  TestSource test;
  assert(test.step(signals(1,1,0),0).diagnostic==Diagnostic::UNSTABLE);
  assert(test.step(signals(1,1,0),49).state==State::UNKNOWN);
  assert(test.step(signals(1,1,0),50).state==State::CHARGING);
  assert(test.step(signals(1,0,1),60).diagnostic==Diagnostic::UNSTABLE);
  assert(test.step(signals(1,1,1),70).diagnostic==Diagnostic::UNSTABLE);
  assert(test.step(signals(1,0,1),80).diagnostic==Diagnostic::UNSTABLE);
  assert(test.step(signals(1,0,1),130).state==State::CHARGE_COMPLETE);
  assert(test.step(signals(1,1,1),140).diagnostic==Diagnostic::UNSTABLE);
  assert(test.step(signals(1,1,1),190).state==State::FAULT);
  test.step(signals(-1,-1,-1),200);
  assert(test.step(signals(-1,-1,-1),250).diagnostic==Diagnostic::INDETERMINATE);
  test.step(signals(0,0,0),260);
  assert(test.step(signals(0,0,0),310).state==State::USB_DISCONNECTED);
  TestSource wrap;
  wrap.step(signals(-1,1,0),UINT32_MAX-20);
  assert(wrap.step(signals(-1,1,0),28).diagnostic==Diagnostic::UNSTABLE);
  assert(wrap.step(signals(-1,1,0),29).state==State::CHARGING);
  TestSource immediate(0);
  assert(immediate.step(signals(-1,0,1),0).state==State::CHARGE_COMPLETE);
  std::cout << "Charging monitor tests passed\n";
}
