#pragma once
#include "common.hpp"
#include "../frames/sfas_frames.h"
namespace sf::adapt {
// Batch transport: evaluate frames in order, but at most ONE de-restriction
// per poll. No writes, no boost/OEM table and no CPU floor decisions here.
struct FastBudget {
    std::array<int64_t,5> ring{};
    unsigned head=0,count=0;
    int target=0;int64_t refresh=0,last=0,holdUntil=0,alarmAt=0;
    double one=NAN,five=NAN;
    Str reason="warming";
    void clear(){*this=FastBudget{};}
    bool cooling(int64_t now)const{return now<holdUntil;}
    bool feed(const sfas_frame_batch& b,int fps,int64_t after,int64_t now){
        if(!b.n||b.n>SFAS_BATCH_CAP||fps<15||fps>240||b.refresh_period_ns<3000000||
           b.refresh_period_ns>100000000||b.last_present_ns<=0||b.last_present_ns>now||now-b.last_present_ns>250000000){clear();return false;}
        int64_t first=b.last_present_ns;
        for(size_t i=0;i<b.n;++i){const auto x=b.dt_ns[i];if(x<1000000||x>250000000||x>=first){clear();return false;}first-=x;}
        if(target!=fps||refresh!=b.refresh_period_ns||(last&&last!=first))clear();
        target=fps;refresh=b.refresh_period_ns;
        const double budget=std::max(1.e9/fps,double(refresh));
        // Ceil to the longest legitimate vsync beat (allow 1000/1001 clocks).
        const double units=budget/refresh;
        const double slow=std::max(1.,std::ceil(units-.025))*refresh;
        const double fiveLimit=std::max(5*budget*1.18,std::ceil(5*units-.025)*refresh*1.05);
        bool signal=false;double worst=0,peak=0;
        for(size_t i=0;i<b.n;i++){
            const int64_t dt=b.dt_ns[i];first+=dt;
            if(first-dt<after)continue;
            worst=std::max(worst,dt/budget);
            ring[head]=dt;head=(head+1)%5;count=std::min(5u,count+1);
            int64_t span=0;int late=0;
            for(unsigned k=0;k<count;++k){span+=ring[k];late+=ring[k]>slow*1.12;}
            if(count==5)peak=std::max(peak,span/(5*budget));
            const bool burst=count==5&&span>fiveLimit&&(late>=2||span>=7.5*budget);
            const bool hitch=dt>std::max(slow*1.5,2.25*budget);
            if(burst||hitch){
                if(!signal||hitch)reason=hitch?"single":"five";
                signal=true;alarmAt=first;
            }
        }
        last=b.last_present_ns;one=worst?worst:NAN;five=peak?peak:NAN;
        if(signal)holdUntil=now+900000000;
        else if(!cooling(now))reason=count==5?"steady":"warming";
        return signal;
    }
};
}
