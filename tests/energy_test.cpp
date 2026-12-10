#include "../native/tuner/sfas_tuner.h"
#include "../native/tuner/energy.hpp"
#include <cassert>
#include <cstdio>
#include <memory>
#include <vector>

static bool near(double a,double b){return std::abs(a-b)<1.e-6;}
static void totals() {
    sfas_energy::Totals a,b;
    assert(std::isnan(a.perFrame()) && std::isnan(a.framesPerJoule()));
    assert(a.addMean(2000,6000000000ULL,360));
    assert(b.addMean(3000,8000000000ULL,600));
    assert(a.merge(b) && near(a.mj,36000) && a.frames==960 && a.ns==14000000000ULL);
    assert(near(a.perFrame(),37.5) && near(a.framesPerJoule(),1000./37.5) && near(a.mw(),36000./14));
    assert(!a.addMean(NAN,5000000000ULL,300) && !a.add(1.,UINT64_MAX,10));
    assert(sfas_energy::allowed(2100,2000) && !sfas_energy::allowed(2100.001,2000));
    assert(sfas_energy::allowed(4150,4000) && !sfas_energy::allowed(4150.001,4000));
    assert(!sfas_energy::costWin(28.5,30.) && sfas_energy::costWin(28.49,30.));
    assert(!sfas_energy::costWin(7.5,8.) && sfas_energy::costWin(7.49,8.));
}
enum Scenario {POWER,WIN,HIGH_DRAW,ONE_PASS_DRAW,ONE_PASS_COST,INSUFFICIENT,NO_GROUP,CHANGED_GROUP,FAILED_LOW,SECOND_CHANGES,CONFIRM_MISSING,WEIGHTED,POWER_NEAR};
static void run(Scenario m) {
    const uint32_t opp[]={400000,800000,1200000,1600000,2000000};
    sfas_policy pol{opp,5,0,4};
    sfas_config c{};sfas_config_default(&c,60,50);
    c.max_floor_steps=0;
    if(m!=POWER&&m!=POWER_NEAR)c.objective=SFAS_OBJECTIVE_EFFICIENCY;
    std::unique_ptr<sfas_tuner,decltype(&sfas_tuner_destroy)> t(sfas_tuner_create(&c,&pol,1),sfas_tuner_destroy);
    assert(t);
    unsigned visits[5]={},n=0;
    const double base=m==HIGH_DRAW?4000.:2000.;
    std::vector<int> order;
    sfas_status st{};sfas_candidate k{};
    for(;;) {
        assert(!sfas_tuner_status(t.get(),&st)&&!sfas_tuner_next(t.get(),&k));
        if(st.state!=SFAS_RUNNING)break;
        assert(++n<=c.max_windows);
        const unsigned cap=k.max_idx[0];
        const bool confirm=k.phase==SFAS_VERIFY;
        if(confirm){++visits[cap];order.push_back(cap);}
        const bool second=confirm&&visits[cap]==2;
        const unsigned count=m==WEIGHTED&&second?900:480;
        uint64_t interval=cap>=2?12500000:cap==1?15625000:23000000;
        double mw=cap==1?base:cap==2?base+80:base+650+100*cap;
        uint64_t group=10;
        switch(m) {
        case HIGH_DRAW: if(cap==2)mw=base+151;break;
        case ONE_PASS_DRAW: if(cap==2&&second)mw=base+110;break;
        case ONE_PASS_COST: if(cap==2&&second)interval=15384615;break;
        case INSUFFICIENT: if(cap==2)interval=14925373;break;
        case NO_GROUP: group=0;mw=NAN;break;
        case CHANGED_GROUP: if(cap!=1)group=11;break;
        case FAILED_LOW: break;
        case SECOND_CHANGES: if(cap==2&&second)group=11;break;
        case CONFIRM_MISSING: if(confirm&&second){group=0;mw=NAN;}break;
        case WEIGHTED: if(cap==2&&second)mw=2060;break;
        case POWER_NEAR: if(cap>=2)mw=base+75+cap;break;
        default: break;
        }
        // At both rates the windows have >=300 new presentations and >=6s.
        std::vector<uint64_t> dt(count,interval);
        if(m==FAILED_LOW&&cap==2&&confirm)for(unsigned i=0;i<5;i++)dt[i*95]=23809524;
        sfas_window w{dt.data(),dt.size(),SFAS_WIN_STEADY,mw,group,8333333,1};
        assert(!sfas_tuner_submit(t.get(),k.ticket,&w));
    }
    sfas_energy_result e{};
    assert(st.achieved && st.avg_fps>=60 && st.low1_fps>=50 && !sfas_tuner_energy(t.get(),&e));
    printf("energy_case=%u cap=%u windows=%u grade=%u reason=%u mean_mW=%.2f ref_mW=%.2f mJ_frame=%.4f frames_J=%.2f\n",
           unsigned(m),unsigned(k.max_idx[0]),st.windows_used,unsigned(st.grade),unsigned(e.reason),
           e.verified_power_mw,e.reference_power_mw,e.mj_per_frame,e.frames_per_joule);
    fflush(stdout);
    assert(order.size()>=2 && std::equal(order.begin(),order.end(),order.rbegin()));
    if(m==WIN||m==WEIGHTED) {
        assert(k.max_idx[0]==2 && st.grade==SFAS_EFFICIENCY_COMPARED && e.reason==SFAS_E_EFF_WIN && e.peers>=1);
        assert(near(e.reference_power_mw,2000.) && near(1000.,e.mj_per_frame*e.frames_per_joule));
        if(m==WIN)assert(near(e.verified_power_mw,2080.)&&near(e.mj_per_frame,26.)&&e.presented==960);
        else {
            assert(e.presented==1380 && e.duration_ns==17250000000ULL);
            assert(near(e.energy_mj,2080.*6+2060.*11.25));
            assert(near(e.mj_per_frame,e.energy_mj/1380));
        }
    }else {
        assert(k.max_idx[0]!=2 && st.grade!=SFAS_EFFICIENCY_COMPARED);
        assert(k.max_idx[0]==1);
        if(m==HIGH_DRAW||m==ONE_PASS_DRAW)assert(e.reason==SFAS_E_POWER_GUARD);
        if(m==ONE_PASS_COST||m==INSUFFICIENT||m==POWER_NEAR)assert(e.reason==SFAS_E_TIE);
        if(m==NO_GROUP||m==CHANGED_GROUP||m==CONFIRM_MISSING||m==SECOND_CHANGES){
            auto why=(m==CHANGED_GROUP||m==SECOND_CHANGES)?SFAS_E_UNVERIFIED:SFAS_E_NO_PAIR;
            assert(e.reason==why&&e.peers==0&&std::isnan(e.reference_power_mw)&&std::isnan(e.mj_per_frame));
        }
        if(m==POWER)assert(e.reason==SFAS_E_POWER_FIRST&&near(e.verified_power_mw,2000.)&&near(e.mj_per_frame,31.25));
    }
}
int main(){
    totals();
    for(unsigned m=POWER;m<=POWER_NEAR;++m)run(Scenario(m));
    puts("PASS 13 efficiency contrasts + weighted energy arithmetic (synthetic)");
}
