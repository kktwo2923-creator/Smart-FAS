#include "../native/app/guard.hpp"
#include <cassert>
#include <iostream>
using namespace sf;
using namespace sf::adapt;
int main(){
    const Str p="some avg10=14.99 avg60=11.00 avg300=8.90 total=101\nfull avg10=0.00 avg60=0.00 avg300=0.00 total=0";
    assert(pressure10(p)==14.99);
    for(Str bad:{"","full avg10=0.00","some avg10=3.4x","some avg10=0.02 avg10=0.00", "some avg10=-1.99","some avg10=nan","some avg10=101.00","some avg10=1e-2","some avg10=1.00\nsome avg10=5.00","some avg10=0.00"})assert(!std::isfinite(pressure10(bad)));
    auto check=[&](Str status,Str level,int temp,Str psi,bool guard=true,int heat=0){return checkHealth(status,level,temp,heat,psi,guard).why;};
    assert(check("Discharging","16",100,p)=="ok");
    assert(check("Discharging","16",409,p)=="ok");
    assert(check("Discharging","16",410,p)=="thermal");
    assert(check("Discharging","16",320,p,true,1)=="thermal");
    assert(check("Charging","80",330,p)=="charging");
    assert(check("Charging","80",330,p,false)=="ok");
    assert(check("Full","100",330,p,false)=="ok");
    assert(check("Unknown","50",330,p,false)=="battery_unknown");
    assert(check("Discharging","0",330,p,false)=="low_battery");
    assert(check("Discharging","15",330,p,false)=="low_battery");
    assert(check("Discharging","15x",330,p)=="battery_unknown");
    assert(check("Discharging","101",330,p)=="battery_unknown");
    assert(check("Discharging","16",330,"")=="psi_unknown");
    assert(check("Discharging","16",330,"some avg10=15.00 avg60=0.00 avg300=0.00 total=0")=="pressure");
    std::cout<<"PASS strict CPU PSI parsing and power/thermal policy boundaries\n";
}
