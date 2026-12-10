#pragma once
#include "runtime_log.hpp"
#include "../frames/sfas_identity.h"

namespace sf {
// Output-only lane. No Device, Ledger, tuner, foreground permission or notification object is accessible here.
inline constexpr int64_t identityTtlNs=2200000000LL;
inline bool isOne(const Str &s,std::initializer_list<const char*> items){for(auto x:items)if(s==x)return true;return false;}
inline bool safeFrameStage(const Str &s){return isOne(s,{"not_sampled","ok","warmup","not_allowlisted","no_fresh_frames","ring_discontinuity","system_read_failed","layer_unproven","foreground_overlay","modal_or_unknown_overlay","foreground_unproven"});}
inline bool safeGate(const Str &s){return isOne(s,{"clear","overlay","unconfirmed"});}
struct AppEvidence {
    Str state="not_sampled",pkg;
    uint32_t pid=0;
    uint64_t generation=0;
    int64_t at=0;
    bool fresh(int64_t now)const{return at>0&&now>=at&&now-at<=identityTtlNs;}
    bool confirmed(int64_t now)const{return fresh(now)&&state=="confirmed"&&pid>0&&generation>0&&pkgok(pkg);}
    Str fields(int64_t now)const{
        const bool recent=fresh(now),ok=confirmed(now);
        return Str("\"app_identity\":")+json(ok?"confirmed":recent&&state!="confirmed"?state:at?"unknown":"not_sampled")+
            ",\"app_identity_source\":"+(ok?"\"visible_apps_pid\"":"null")+
            ",\"app_identity_package\":"+(ok?json(pkg):"null")+",\"app_identity_pid\":"+(ok?std::to_string(pid):"null")+
            ",\"app_identity_age_ms\":"+(recent?std::to_string((now-at)/1000000):"null");
    }
};
struct IdentitySampler {
    using Fn=int(*)(const char *const*,size_t,sfas_identity*);
    Fn probe=sfas_identity_inspect;
    AppEvidence last;
    void reset(){last={};}
    const AppEvidence &sample(const std::vector<const char*> &allow,int64_t now){
        if(last.at&&now>=last.at&&now-last.at<1000000000LL)return last;
        sfas_identity r{};const auto rc=probe(allow.data(),allow.size(),&r);
        last={};last.at=now;
        if(rc==SFAS_IDENTITY_CLEAR && r.pid_confirmed && r.pid && r.start_ticks && r.user_id==0 &&
           pkgok(r.package) && std::any_of(allow.begin(),allow.end(),[&](auto p){return p&&Str(p)==r.package;})){
            last.state="confirmed";last.pkg=r.package;last.pid=r.pid;last.generation=r.start_ticks;
        }else last.state=rc==SFAS_IDENTITY_FOREIGN?"not_target":rc==SFAS_IDENTITY_STALE?"process_unconfirmed":"unknown";
        return last;
    }
};
struct LastGame {
    Str pkg,frame="not_sampled",gate="unconfirmed";
    uint32_t pid=0;
    int64_t when=0;
    bool applied=false;
    Str encode()const{return pkg+" "+std::to_string(pid)+" "+std::to_string(when)+" "+frame+" "+gate+" "+(applied?"1":"0")+"\n";}
    Str jsonValue()const{
        if(!pkgok(pkg)||!pid||when<=0||!safeFrameStage(frame)||!safeGate(gate))return "null";
        return "{\"pkg\":"+json(pkg)+",\"pid\":"+std::to_string(pid)+",\"time_ms\":"+std::to_string(when)+",\"frame_status\":"+json(frame)+
            ",\"control_gate\":"+json(gate)+",\"applied_seen\":"+(applied?"true":"false")+"}";
    }
};
inline Str readLast(const Str &dir,const Config &cfg){
    const auto s=privateRead(dir+"/last_game",768);if(!s)return "null";
    Lines in(*s);LastGame r;Str pid,when,applied,extra;
    if(!(in>>r.pkg>>pid>>when>>r.frame>>r.gate>>applied)||(in>>extra)||!digits(pid)||!digits(when)||!cfg.games.count(r.pkg))return "null";
    auto p=integer(pid),t=integer(when);
    if(!p||*p<=0||*p>INT32_MAX||!t||*t<=0||*t>9007199254740991LL||!isOne(applied,{"0","1"}))return "null";
    r.pid=(uint32_t)*p;r.when=*t;r.applied=applied=="1";return r.jsonValue();
}
} // namespace sf
