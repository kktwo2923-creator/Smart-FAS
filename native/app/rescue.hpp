#pragma once
#include "adaptive.hpp"
#include "../frames/sfas_frames.h"
namespace sf::adapt {
// The before/after comparison is evidence of a coincident response, never a
// causal energy or FPS claim. Samples only enter while the verified floor is held.
struct RescueReview {
    Str result="none";
    unsigned evaluated=0,improved=0,misses=0;
    int64_t since=0,until=0,end=0;
    int main=-1,prime=-1,gear=0;
    bool witnessed=false,invalid=false;
    double beforeFps=0,beforeP90=0;
    std::vector<uint64_t> samples;
    bool active()const{return since>0;}
    bool blocked()const{return misses>=2;}
    void start(const Pulse &p,int m,int q,int target,int64_t now,int64_t limit){
        samples.clear();since=now;until=limit;end=0;
        beforeFps=p.fps;beforeP90=p.p90;main=m;prime=q;gear=target;
        invalid=false;witnessed=false;result="pending";
    }
    void add(const sfas_frame_batch &b,int m,int target,bool proof){
        if(!active())return;
        if(m!=main||target!=gear||b.n<1||b.n>SFAS_BATCH_CAP){invalid=true;return;}
        int64_t t=b.last_present_ns;
        for(size_t i=0;i<b.n;++i){if(b.dt_ns[i]<ms||b.dt_ns[i]>250*ms){invalid=true;return;}t-=b.dt_ns[i];}
        for(size_t i=0;i<b.n;++i){
            const auto prev=t;t+=b.dt_ns[i];
            if(prev<since||t>until)continue;
            if((end&&end!=prev)||samples.size()>=256){invalid=true;return;}
            samples.push_back(uint64_t(b.dt_ns[i]));end=t;
        }
        witnessed|=proof;
    }
    void finish(bool complete){
        if(!active())return;
        uint64_t span=0;for(auto ns:samples)span+=ns;
        result="unconfirmed";
        if(complete && !invalid && witnessed && samples.size()>=8 && span>=200*ms &&
           since<until && beforeFps>0 && beforeP90>0){
            std::sort(samples.begin(),samples.end());
            const double afterFps=samples.size()*1.e9/span,afterP90=samples[(samples.size()*9-1)/10];
            // A gain on one axis may not hide a material regression on the other.
            const bool gain=(afterFps>=beforeFps*1.04 && afterP90<=beforeP90*1.02) ||
                            (afterP90<=beforeP90*.93 && afterFps>=beforeFps*.99);
            result=gain?"improved":"neutral"; ++evaluated;
            if(gain){++improved;misses=0;}
        }
        if(result!="improved")++misses;
        since=until=end=0; samples.clear();
    }
};
} // namespace sf::adapt
