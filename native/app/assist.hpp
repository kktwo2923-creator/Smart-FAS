#pragma once
#include "residency.hpp"
#include "guard.hpp"
#include "rescue.hpp"
#include "identity_evidence.hpp"
#include "../probe/sfas_queue.h"
#include "../frames/sfas_frames.h"
#include <memory>

namespace sf::adapt {
struct Stats {
    unsigned features=0,changes=0,rescues=0;
    int requested=0,target=0,main=-1,prime=-1;
    Str action="off",queue="off";
    double submit=NAN,pid=NAN,share=NAN;
    std::optional<bool> match;
    Options options{};
    Goals working{NAN,NAN};
    Health health{};
    Str cadence="unknown",review="none";
    unsigned evaluated=0,improved=0;
    Str adaptiveFields()const{
        if(!(features&Dynamic)||action=="replay")return "";
        return options.fields()+",\"working_avg\":"+num(working.avg)+",\"working_low\":"+num(working.low)+
           ",\"guard_reason\":"+json(health.why)+",\"psi_pct\":"+num(health.psi)+",\"cadence_kind\":"+json(cadence)+
           ",\"rescue_result\":"+json(review)+",\"rescue_evaluated\":"+std::to_string(evaluated)+
           ",\"rescue_improved\":"+std::to_string(improved);
    }
    void resetRate(){submit=NAN;match.reset();}
    Str pack()const{
        if(!features)return "";
        auto name=[](int id){return id<0?Str("null"):json("policy"+std::to_string(id));};
        return ",\"features\":"+std::to_string(features)+",\"requested_fps\":"+std::to_string(requested)+
             ",\"effective_fps\":"+std::to_string(target)+",\"gear_changes\":"+std::to_string(changes)+
             ",\"pid_output\":"+num(pid)+",\"assist_action\":"+json(action)+",\"rescue_count\":"+std::to_string(rescues)+
             ",\"main_policy\":"+name(main)+",\"prime_policy\":"+name(prime)+",\"main_share_pct\":"+num(share)+
             ",\"submit_fps\":"+num(submit)+",\"queue_state\":"+json(queue)+
             ",\"submit_match\":"+(match?(*match?"true":"false"):"null")+adaptiveFields();
    }
};
// Compare counts over similar elapsed times, not individual surfaces or frames.
struct SubmitRate {
    int64_t at=0,present=0;
    uint64_t baseline=0,frames=0;
    void feed(const sfas_queue_sample &q,int64_t now,const sfas_frame_batch &b,Stats &a){
        const auto mark=[&](){at=now;present=b.last_present_ns;baseline=q.count;frames=0;};
        if(!at||now<=at||now-at>1800*ms||q.count<baseline||b.last_present_ns<=present){
            a.resetRate();a.queue="attached";mark();return;
        }
        frames+=b.n;
        if(!q.last_ns || q.last_ns>uint64_t(now)||uint64_t(now)-q.last_ns>350*ms){
            a.queue="stale";a.resetRate();mark();return;
        }
        const int64_t interval=now-at,display=b.last_present_ns-present;
        if(interval<650*ms)return;
        a.resetRate();a.queue="stale";
        const auto count=q.count-baseline;
        if(count>=5 && count<=1000 && display>0 && std::abs(interval-display)<=120*ms && frames>=5){
            a.submit=count*1.e9/interval;
            const double shown=frames*1.e9/display;
            a.match=std::abs(a.submit-shown)<=std::max(3.,shown*.12);
            a.queue="ready";
        }
        mark();
    }
};
struct Queue {
    std::unique_ptr<sfas_queue,decltype(&sfas_queue_close)> q{nullptr,sfas_queue_close};
    SubmitRate rate;
    uint64_t generation=0; uint32_t pid=0;
    bool attempted=false; int64_t latest=0;
    void close(Stats &a,const Str &why){q.reset();latest=0;rate={};a.resetRate();a.queue=why;}
    void poll(const AppEvidence &app,const Str &pkg,const sfas_frame_batch &b,Stats &a){
        if(!app.confirmed(bootNs()) || app.pkg!=pkg){
            if(q)attempted=false; // allow a fresh anchor after a temporary WMS miss
            close(a,"identity_lost");return;
        }
        if(pid!=app.pid||generation!=app.generation){
            close(a,"waiting");pid=app.pid;generation=app.generation;attempted=false;
        }
        if(!q){
            if(attempted)return;
            attempted=true;
            sfas_queue *next=nullptr;auto rc=sfas_queue_open(pid,generation,&next);
            a.queue=sfas_queue_status(rc);q.reset(next);
            if(rc||!q)return;
        }
        sfas_queue_sample current{};
        if(int rc=sfas_queue_read(q.get(),&current)){close(a,sfas_queue_status(rc));return;}
        const auto now=mono();
        latest=current.count && current.last_ns>0 && current.last_ns<=uint64_t(now) &&
            uint64_t(now)-current.last_ns<=350*ms ? int64_t(current.last_ns):0;
        if(!b.n){rate={};a.resetRate();a.queue=latest?"attached":"waiting";return;}
        rate.feed(current,now,b,a);
    }
};
inline uint32_t reportFor(Device& d,const Domain &dom,const Pair &allowed,int64_t now){
    if(!d.m||now<=0)return 0;
    uint64_t stamp=0;uint32_t freq=0;
    for(auto cpu:dom.online){
        sfas_freq_sample x{};
        auto rc=sfas_freq_read(d.m,cpu,&x,&d.err);
        if(rc==SFAS_PROBE_NO_EVENT)continue;
        if(rc!=SFAS_PROBE_OK || x.timestamp_ns>uint64_t(now))return 0;
        if(x.count&&x.timestamp_ns>stamp){stamp=x.timestamp_ns;freq=x.khz;}
    }
    if(!stamp||uint64_t(now)-stamp>1200*ms||freq<allowed.lo||freq>allowed.hi)return 0;
    return freq;
}
struct Loop {
    Queue queue;
    Residency residency;
    Leader leader; Control control;
    Gear gear;
    RescueReview review;
    bool trusted=false;
    int stable=0;
    int64_t lastGuard=0,lastGuardLog=0;
    void unlearn(){trusted=false;stable=0;}
    void cadenceVote(const Pulse &p){
        if(p.cadence==gear.target){stable=std::min(2,stable+1);if(stable==2)trusted=true;}
        else stable=0;
    }
    int prime=-1;
    int64_t lastScan=0,proofAt=0,last=0;
    int64_t span=0;uint32_t pid=0;uint64_t generation=0;
    std::vector<uint64_t> shortFrames;
    explicit Loop(const Profile &p):gear(p.target,p.options.autoLow?15:p.low){}
    void breakWindow(){last=span=0;shortFrames.clear();gear.forget();control.resetVotes();}
    std::optional<Pulse> take(const sfas_frame_batch& b,int64_t after){
        if(!b.n||b.n>SFAS_BATCH_CAP)return {};
        int64_t begin=b.last_present_ns;
        for(size_t j=0;j<b.n;j++)begin-=b.dt_ns[j];
        if(last && last!=begin)breakWindow();
        for(size_t j=0;j<b.n;j++){
            if(begin>=after){shortFrames.push_back(uint64_t(b.dt_ns[j]));span+=b.dt_ns[j];}
            begin+=b.dt_ns[j];
        }
        last=b.last_present_ns;
        if(span<300*ms || (shortFrames.size()<8 && span<1100*ms))return {};
        const auto p=describe(shortFrames,b.refresh_period_ns);
        shortFrames.clear();span=0;return p;
    }
};
}
