#pragma once
#include "hardware.hpp"
#include "../tuner/pacing.hpp"
#include <limits>

// No I/O and no write permission here. A proposal must pass Session's gates.
namespace sf::adapt {
constexpr int64_t ms=1000000;
struct Pulse {
    double fps=0, seconds=0, lateTail=0, p90=0;
    int cadence=0;
    bool isolated=false;
    bool fractional=false;
    double expectedTailNs=0;
};
inline Pulse describe(const std::vector<uint64_t>& d, int64_t period) {
    if(d.size()<8 || d.size()>1024 || period<3*ms || period>100*ms)return {};
    uint64_t span=0;
    for(auto n:d){if(n<ms||n>250*ms)return {};span+=n;}
    if(span<250*ms||span>1400*ms)return {};
    auto sorted=d;
    std::sort(sorted.begin(),sorted.end());
    const double med=sorted[d.size()/2], fps=d.size()*1e9/span;
    const double worst=sorted.back(), p90=sorted[(d.size()*9-1)/10];
    // A lone stall does not authorize a boost. Never remove it from the long window.
    Pulse p{fps,span/1e9,worst,p90,0,worst>1.38*med && sorted[d.size()-2]<1.14*med};
    const auto k=std::lround(med/period);
    if(k<1 || k>10)return p;
    const double nominal=k*double(period);
    size_t near=0;
    for(auto n:d)near+=std::abs(n-nominal)<=std::max(400000.,nominal*.04);
    const bool uniform=near*100>=d.size()*96 && worst<=nominal*1.16;
    // Require mode + presentation evidence. Fractional cadence (e.g. 60 on
    // 165 Hz) must occupy both adjacent vsync counts with bounded phase drift.
    for(int gear:{24,25,30,40,45,48,50,60,72,75,80,90,96,100,120,144,165,180,200,240}){
        if(std::abs(fps-gear)>=gear*.012)continue;
        if(uniform && std::abs(1.e9/nominal-gear)<gear*.012){p.cadence=gear;break;}
        const double ratio=1e9/gear/period;
        const int lower=int(std::floor(ratio));
        if(lower<1||ratio-lower<.09||ratio-lower>.91||d.size()<16)continue;
        double phase=0,lo=0,hi=0;size_t shortN=0;bool valid=true;
        for(auto n:d){
            const double turns=double(n)/period;
            const auto ticks=std::lround(turns);
            if((ticks!=lower && ticks!=lower+1)||std::abs(turns-ticks)>.09){valid=false;break;}
            shortN+=ticks==lower;phase+=ticks-ratio;
            lo=std::min(phase,lo);hi=std::max(phase,hi);
            if(hi-lo>1.09){valid=false;break;}
        }
        if(valid&&shortN>=2&&d.size()-shortN>=2){
            p.cadence=gear;p.fractional=true;p.expectedTailNs=(lower+1)*double(period);break;
        }
    }
    return p;
}
// Dynamic decisions only. Neither the stored goals nor the strict replay tuner
// use this derived guard band. The allowance is a minimum, not a second margin.
struct Goals {double avg,low;};
inline Goals goals(int target,int manualLow,int64_t period,const Options &o){
    if(target<15 || target>240 || manualLow<5 || manualLow>240)return {NAN,NAN};
    const auto slack=std::max(.0015,o.marginX10/600.0);
    const double avg=target*std::clamp(1.-slack+o.trimPm*.001,.95,1.);
    if(!o.autoLow)return {avg,double(manualLow)};
    double low=std::ceil(target*.80);
    if(period>=3*ms && period<=100*ms){
        // Allow the slower of two legal presentation beats. This passive
        // estimate must never authorize trimming without a real phase check.
        const double beats=1.e9/target/period;
        if(beats>=1. && std::abs(beats-std::round(beats))>=.09){
            const auto tail=std::ceil(beats)*period;
            low=std::min(low,std::floor(.99e9/tail));
        }
    }
    return {avg,std::max(5.,std::min(low,std::floor(avg)))};
}
struct Gear {
    int ceiling,low,target,vote=0; unsigned changes=0,consecutive=0;
    int64_t changedAt=0; double span=0;
    Gear(int cap,int floor):ceiling(cap),low(floor),target(cap){}
    void forget(){vote=0;consecutive=0;span=0;}
    bool update(const Pulse &p,int64_t now,bool unrestricted){
        int pick=p.cadence;
        // Returning to an irregular, faster scene must not strand us in a menu gear.
        if(!pick && target<ceiling && p.fps>=target*1.15)pick=ceiling;
        pick=std::min(pick,ceiling);
        if(!pick||pick<low||pick==target||(pick<target&&!unrestricted)) {forget();return false;}
        if(pick!=vote){forget();vote=pick;}
        ++consecutive;span+=p.seconds;
        const bool up=pick>target;
        if(consecutive<(up?2u:5u)||span<(up?.60:2.4)||
           (changedAt && now-changedAt<(up?800:5000)*ms))return false;
        target=pick;changedAt=now;++changes;forget();return true;
    }
};
// Process CPU-residency deltas, not system busy time or frequency event counts.
struct Leader {
    std::vector<double> share;
    int index=-1,pending=-1,streak=0;
    void clear(){share.clear();index=pending=-1;streak=0;}
    void feed(const std::vector<uint64_t>& ticks){
        double total=0;for(auto x:ticks)total+=x;
        if(ticks.empty()||total<3){clear();return;}
        if(share.size()!=ticks.size())clear();
        const bool fresh=share.empty();share.resize(ticks.size());
        int winner=0;
        for(size_t j=0;j<ticks.size();++j){
            const double raw=ticks[j]/total;
            share[j]=fresh?raw:.6*share[j]+.4*raw;
            if(share[j]>share[winner])winner=int(j);
        }
        if(index>=0 && share[index]<.18)index=-1;
        double runner=0;
        for(size_t j=0;j<share.size();++j)if(int(j)!=winner)runner=std::max(runner,share[j]);
        if(share[winner]<.35 || winner==index || (index<0 && share[winner]<runner+.08) || (index>=0&&share[winner]<share[index]+.12)){
            pending=-1;streak=0;return;
        }
        if(pending!=winner){pending=winner;streak=0;}
        if(++streak>=2){index=winner;streak=0;pending=-1;}
    }
};
inline int primeDomain(const sfas_topology *t,const std::vector<Domain>& v){
    if(!t||!t->cpus||v.size()<2)return -1;
    int winner=-1;unsigned first=0,second=0;
    for(size_t j=0;j<v.size();++j){
        unsigned score=0;
        if(v[j].online.empty())return -1;
        for(auto cpu:v[j].online){
            unsigned cap=0;
            for(size_t k=0;k<t->cpu_count;++k){const auto &c=t->cpus[k];
                if(c.cpu==cpu && c.capacity.status==SFAS_PROBE_OK)cap=c.capacity.value;
            }
            if(!cap || cap>4096 || (score&&cap!=score))return -1;
            score=cap;
        }
        if(score>first){second=first;first=score;winner=int(j);}else second=std::max(second,score);
    }
    return winner>=0 && first*100>=second*108 && v[winner].online.size()<=2?winner:-1;
}

struct Pid {
    double sum=0,prev=0,diff=0,output=0;bool seeded=false;
    double feed(double error,double seconds){
        if(!std::isfinite(error)||!(seconds>=.1&&seconds<=1.4)){*this=Pid{};return 0;}
        const double e=std::clamp(error,-.6,.8);
        if(e*prev<0)sum*=.2;
        if(std::abs(e)<.018)sum*=.65;
        diff=.68*diff+(seeded?.32*(e-prev)/seconds:0.);
        const double next=std::clamp(sum+e*seconds,-.30,.40);
        const double out=1.45*e+.50*next+.045*std::clamp(diff,-2.,2.);
        if(std::abs(out)<1||out*e<0)sum=next;
        prev=e;seeded=true;
        return output=std::clamp(out,-1.,1.);
    }
};
struct Choice {int index=-1; Pair pair{}; Str action="steady";};
struct Control {
    Pid pid;
    int run=0,stress=0,lastMain=-1,slot=-1;
    int64_t lastChange=0,until=0,restUntil=0;
    unsigned rescues=0;
    Pair before{};
    bool inPulse()const{return slot>=0;}
    void resetVotes(){pid={};stress=run=0;}
    Choice restore(int64_t now){
        if(!inPulse())return {};
        const int j=slot;slot=-1;until=0;restUntil=now+4000*ms;
        resetVotes();lastChange=now;return {j,before,"recover"};
    }
    Choice decide(const Pulse &p,int target,int low,int main,int prime,double primeShare,
                  int64_t reported,bool fresh,int64_t now,const std::vector<Domain>& v,const std::vector<Pair>& last,
                  const Options &opt=Options{},int64_t period=0){
        if(inPulse()){
            if(now>=until || !reported || !fresh || main<0)return restore(now);
            return {-1,{},"rescue"};
        }
        if(p.seconds<=0 || target<15 || main<0 || v.size()!=last.size() || size_t(main)>=v.size()){
            resetVotes();return {-1,{},"waiting"};
        }
        if(main!=lastMain){resetVotes();lastMain=main;}
        const auto &opp=v[main].opp;
        if(opp.empty())return {-1,{},"waiting"};
        const auto here=last[main];
        const bool capped=here.hi<v[main].base.hi;
        const auto guard=goals(target,low,period,opt);
        if(!std::isfinite(guard.avg)||!std::isfinite(guard.low)||!(p.fps>0)){
            resetVotes();return {-1,{},"waiting"};
        }
        const bool conservative=opt.style=="safe",performance=opt.style=="sport";
        const bool fraction=p.fractional && p.cadence==target && p.expectedTailNs>0;
        const double tailBudget=fraction?p.expectedTailNs:1.e9/target;
        const double mean=guard.avg/p.fps-1,tail=p.p90*guard.low/1e9-1;
        const bool flat=p.cadence && p.cadence<target;
        // Reject phase-clustered slow beats even if their average looks right.
        const bool healthyTail=p.p90<=tailBudget*1.08 && p.lateTail*guard.low<=1.e9;
        const bool safe=p.fps>=guard.avg && healthyTail;
        const double error=p.isolated?0.:std::max(mean,tail)-(safe?.035:0.);
        const double u=pid.feed(error,p.seconds);
        if(!fresh){resetVotes();return {-1,{},"waiting"};}
        if(capped && !p.isolated && (flat||u>.045||mean>.04||tail>.01)){
            resetVotes();lastChange=now;
            return {main,v[main].base,"boost"}; // undo our cap before testing a floor
        }
        if(flat||p.isolated){resetVotes();return {};}
        if(!conservative && !fraction && primed(prime,v,reported,primeShare) && u>=(performance?.20:.24) && p.p90*target>1.25e9 &&
           now>=restUntil && rescues<12){
            if(++stress>=2){
                const auto &a=v[prime].opp;const auto base=last[prime];
                // Bounded by both the current max and 60% of the original ceiling.
                const int64_t ceiling=std::min(base.hi,v[prime].base.hi*60/100);
                const auto floor=std::upper_bound(a.begin(),a.end(),ceiling);
                if(floor!=a.begin() && *(floor-1)>base.lo){
                    slot=prime;before=base;until=now+550*ms;lastChange=now;
                    ++rescues;resetVotes();return {prime,{*(floor-1),base.hi},"rescue"};
                }
            }
        }else stress=0;
        // After a rescue, let a full telemetry window settle before trimming again.
        if(safe && u<-.025 && !p.isolated && (!restUntil || now>=restUntil+2000*ms)){
            const int votes=conservative?6:performance?8:4;
            run=std::min(votes,run+1);
            if(run>=votes && now-lastChange>=(performance?4000:2000)*ms){
                auto it=std::lower_bound(opp.begin(),opp.end(),here.hi);
                if(it!=opp.begin()){
                    const int64_t next=*--it;
                    // Never cut below current demand or more than three native OPPs.
                    const auto orig=v[main].base.hi;
                    const double retain=performance?.90:conservative?.85:.75;
                    const auto top=std::lower_bound(opp.begin(),opp.end(),orig);
                    const int depth=conservative||performance?1:3;
                    if(next>here.lo && next>=reported && next>=orig*retain &&
                       top-it<=depth && next<here.hi && (!conservative||orig-next<=400000)){
                        run=0;lastChange=now;
                        return {main,{here.lo,next},"ease"};
                    }
                }
            }
        }else run=0;
        return {};
    }
private:
    static bool primed(int i,const std::vector<Domain>&v,int64_t khz,double share){
        return i>=0 && size_t(i)<v.size() && v[i].opp.size()>=3 && khz>0 && share>=.12;
    }
};
} // namespace sf::adapt
