#include "sfas_tuner.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
using V=std::vector<uint64_t>;
static V tail(double body,double low){V x(480,std::llround(1.e9/body));for(unsigned i=0;i<5;i++)x[40+100*i]=std::llround(1.e9/low);return x;}
int main() {
    puts("model,windows,raised_windows,max_floor_idx,achieved,stop,reproduced,rechecks");
    for(const std::string name:{"cpu_response","unchanged_tail","pacing_60_on_120","pacing_5994_target_60","spike_then_ok","scene_eased","missing_events","too_small_gain","middle_energy","ordinary_no_power"}) {
        uint32_t khz[]={300000,500000,700000,900000,1100000,1400000};sfas_policy pol{khz,6,0,5};
        sfas_config c{};sfas_config_default(&c,name=="pacing_60_on_120"?75.:60.,50.);assert(c.min_duration_ns==6000000000ULL);
        auto t=std::unique_ptr<sfas_tuner,decltype(&sfas_tuner_destroy)>(sfas_tuner_create(&c,&pol,1),sfas_tuner_destroy);assert(t);
        bool previouslyRaised=false;int raised=0,maxIdx=0,step=0;unsigned did=0,rechecks=0;sfas_status st{};
        for(;;){sfas_candidate p{};sfas_tuner_status(t.get(),&st);sfas_tuner_next(t.get(),&p);if(st.state!=SFAS_RUNNING)break;
            assert(++step<=int(c.max_windows));const int lo=p.min_idx[0],hi=p.max_idx[0];if(lo){raised++;previouslyRaised=true;}maxIdx=std::max(lo,maxIdx);
            double fast=hi>=2?72.:44.,slow=hi>=2?57.:42.;
            if(name=="cpu_response"||name=="missing_events")slow=hi<2?42.:lo?57.:46.;
            if(name=="unchanged_tail")slow=46.;
            if(name=="scene_eased")slow=previouslyRaised?57.:45.;
            if(name=="too_small_gain")slow=lo?50.20:49.50;
            V dt=tail(fast,slow);if(name=="pacing_60_on_120")dt.assign(480,16666666);
            if(name=="pacing_5994_target_60")dt.assign(480,16683350);
            if(name=="spike_then_ok"&&step==1){dt.assign(480,15000000);dt[201]=100000000;}
            double power=(hi==3?1750.:2750.+100*hi)+100*lo;
            sfas_window w{};w.present_dt_ns=dt.data();w.n=dt.size();w.flags=SFAS_WIN_STEADY;w.power_group=name=="ordinary_no_power"?0:10;w.power_mw=name=="ordinary_no_power"?NAN:power;
#if SFAS_TUNER_ABI >= 2
            w.display_period_ns=8333333;w.floor_report_mask=name=="missing_events"?0:1;
#endif
            assert(sfas_tuner_submit(t.get(),p.ticket,&w)==SFAS_OK);
        }
#if SFAS_TUNER_ABI >= 2
        sfas_feedback f{};assert(!sfas_tuner_feedback(t.get(),&f));did=f.reproduced;rechecks=f.transient_rechecks;
        if(name=="unchanged_tail")assert(!st.achieved&&raised==1&&maxIdx==1&&st.stop==SFAS_STOP_NO_FLOOR_RESPONSE);
        if(name=="pacing_60_on_120"||name=="pacing_5994_target_60")assert(!st.achieved&&step==2&&!raised&&st.stop==SFAS_STOP_CADENCE);
        if(name=="scene_eased")assert(!st.achieved&&raised==1&&st.stop==SFAS_STOP_PACING_SHIFT);
        if(name=="missing_events")assert(!st.achieved&&raised==1&&f.inconclusive==1);
        if(name=="spike_then_ok")assert(st.achieved&&rechecks==1&&did==0);
        if(name=="cpu_response")assert(st.achieved&&did==1&&st.low1_fps>=50);
        if(name=="middle_energy")assert(st.achieved&&st.grade==SFAS_POWER_COMPARED&&std::abs(st.power_mw-1750.)<1.e-8);
        if(name=="ordinary_no_power")assert(st.achieved&&st.grade==SFAS_FRAME_FEASIBLE&&!raised);
        if(name=="too_small_gain")assert(!st.achieved&&f.rejected==1);
#endif
        printf("%s,%u,%d,%d,%d,%d,%u,%u\n",name.c_str(),st.windows_used,raised,maxIdx,st.achieved,int(st.stop),did,rechecks);
    }
}
