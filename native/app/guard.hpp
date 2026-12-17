#pragma once
#include "common.hpp"
#include <charconv>
namespace sf::adapt {
// Linux PSI: 'some avg10=... avg60=... avg300=... total=...'. Do not
// substitute full or silently treat a malformed/missing pressure source as zero.
inline double pressure10(const Str &raw){
    if(raw.empty()||raw.size()>1024||raw.find('\0')!=Str::npos)return NAN;
    auto decimal=[](const Str &s,const Str &key)->double{
        if(s.compare(0,key.size(),key)!=0)return NAN;
        const Str token=s.substr(key.size());
        const auto dot=token.find('.');
        if(dot<1||dot>3||dot+3!=token.size()||!digits(token.substr(0,dot))||!digits(token.substr(dot+1)))return NAN;
        int hundredths=0;
        for(auto c:token)if(c!='.')hundredths=hundredths*10+c-'0';
        return hundredths<=10000?hundredths/100.:NAN;
    };
    Lines lines(raw);Str line;double result=NAN;bool full=false;
    while(std::getline(lines,line)){
        Lines row(line);Str tag,x,y,z,total,extra;
        if(!(row>>tag>>x>>y>>z>>total)||(row>>extra)||total.rfind("total=",0)!=0||!digits(total.substr(6)))return NAN;
        uint64_t count=0;
        if(std::from_chars(total.data()+6,total.data()+total.size(),count).ec!=std::errc())return NAN;
        const auto v=decimal(x,"avg10=");
        if(!std::isfinite(v)||!std::isfinite(decimal(y,"avg60="))||!std::isfinite(decimal(z,"avg300=")))return NAN;
        if(tag=="some"&&!std::isfinite(result))result=v;
        else if(tag=="full"&&!full)full=true;
        else return NAN;
    }
    return result;
}
struct Health {
    Str why="no_evidence";double psi=NAN;
    bool good()const{return why=="ok";}
};
inline Health checkHealth(const Str &status,const Str &capacity,int temp,int thermal,const Str &pressure,bool onlyBattery){
    const double psi=pressure10(pressure);
    if(thermal!=0||temp<100||temp>=410)return {"thermal",psi};
    const auto soc=integer(capacity);
    if(!soc||!digits(capacity)||*soc>100||*soc<0||
       (status!="Discharging"&&status!="Charging"&&status!="Full"&&status!="Not charging"))return {"battery_unknown",psi};
    if(*soc<=15)return {"low_battery",psi};
    if(onlyBattery && status!="Discharging")return {"charging",psi};
    if(!std::isfinite(psi))return {"psi_unknown",psi};
    if(psi>=15.)return {"pressure",psi};
    return {"ok",psi};
}
inline Health readHealth(const Str &bat,int temp,int thermal,bool onlyBattery){
    const auto start=mono();
    auto s=checkHealth(read(bat+"/status",64),read(bat+"/capacity",16),temp,thermal,
                      read("/proc/pressure/cpu",1024),onlyBattery);
    if(mono()-start>100000000)return {};
    return s;
}
} // namespace sf::adapt
