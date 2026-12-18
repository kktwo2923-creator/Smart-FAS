#pragma once
#include "common.hpp"
#include "identity_evidence.hpp"
#include "../frames/sfas_frames.h"

namespace sf {
// The tracker cannot open probes or CPU nodes. Effective is derived only by
// liveResult after the independent ledger check, never from these events.
enum class TrackState { off, identified, tracking, control_ready };
inline const char *trackName(TrackState s){
    switch(s){case TrackState::identified:return "identified";case TrackState::tracking:return "tracking";
    case TrackState::control_ready:return "control_ready";default:return "off";}
}
struct TrackGate {
    TrackState state=TrackState::off;
    Str pkg,reason="none",layer;
    uint32_t pid=0;uint64_t generation=0,intervals=0;
    int64_t last=0,period=0,submitted=0;
    bool queueFresh=false,presentFresh=false,clear=false;
    void reset(const Str &why="none"){*this=TrackGate{};reason=why;}
    bool same(const AppEvidence &a,int64_t now)const{
        return a.confirmed(now)&&pid==a.pid&&pkg==a.pkg&&generation==a.generation;
    }
    bool bind(const AppEvidence &a,int64_t now){
        if(!a.confirmed(now)||a.pid<2){reset("identity_unconfirmed");return false;}
        if(!same(a,now)){reset("focused");pkg=a.pkg;pid=a.pid;generation=a.generation;}
        state=TrackState::identified;clear=queueFresh=presentFresh=false;submitted=0;
        reason="focused";return true;
    }
    void gap(){last=period=intervals=0;layer.clear();presentFresh=clear=false;
        state=!pid?TrackState::off:queueFresh?TrackState::tracking:TrackState::identified;}
    void submit(int64_t ns,int64_t now){
        queueFresh=pid&&ns>0&&now>=ns&&now-ns<=350000000;
        submitted=queueFresh?ns:0;
        if(!presentFresh){
            state=queueFresh?TrackState::tracking:pid?TrackState::identified:TrackState::off;
            reason=queueFresh?"submission_only":pid?"focused":"none";
        }
    }
    bool presentation(const sfas_frame_batch &b,const sfas_foreground &f,int64_t now){
        if(!pid||!b.n||b.n>SFAS_BATCH_CAP||pkg!=b.pkg||pkg!=f.pkg||!*b.layer||!f.frame_readable||
           (f.gate!=SFAS_GATE_CLEAR&&f.gate!=SFAS_GATE_OVERLAY)||b.last_present_ns<=0||
           now<b.last_present_ns||now-b.last_present_ns>250000000||b.refresh_period_ns<3000000||
           b.refresh_period_ns>100000000){gap();return false;}
        int64_t span=0;
        for(size_t j=0;j<b.n;++j){if(b.dt_ns[j]<1000000||b.dt_ns[j]>250000000){gap();return false;}span+=b.dt_ns[j];}
        if(span>=b.last_present_ns){gap();return false;}
        if(last && (layer!=b.layer||period!=b.refresh_period_ns||last!=b.last_present_ns-span))gap();
        last=b.last_present_ns;period=b.refresh_period_ns;layer=b.layer;intervals+=b.n;
        presentFresh=true;state=TrackState::tracking;
        clear=f.gate==SFAS_GATE_CLEAR&&(f.hud_passed?(f.hud_enabled&&!strcmp(f.hud_reason,"verified")):
            (!*f.hud_reason||!strcmp(f.hud_reason,"none")));
        reason=clear?f.hud_passed?"verified":"clear":"overlay_observed";
        return true;
    }
    bool ready(bool permit,int64_t now){
        if(!presentFresh||now<last||now-last>250000000){gap();return false;}
        state=permit&&clear&&pid?TrackState::control_ready:TrackState::tracking;
        return state==TrackState::control_ready;
    }
};
}
