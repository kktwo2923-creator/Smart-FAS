#include "../native/tuner/pacing.hpp"
#include "../native/tuner/sfas_tuner.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <vector>
using V=std::vector<uint64_t>;
static V tail(double fps=45){V d(400,13888889);for(auto i:{10,110,210,310})d[i]=std::llround(1e9/fps);return d;}
static pacing::Report classify(const V&v,double target=60,uint64_t period=8333333){sfas_metrics m{};assert(!sfas_measure_frames(v.data(),v.size(),&m));return pacing::assess(v.data(),v.size(),target,50,m.avg_fps,m.low1_fps,period);}
static void temporal(){V d(400,16666666);auto r=classify(d,90);assert(r.kind==pacing::UNDER_TARGET_CADENCE);assert(classify(d,60).kind==pacing::STABLE);assert(classify(d,90,0).kind!=pacing::UNDER_TARGET_CADENCE);d[3]=100000000;assert(classify(d,90).kind!=pacing::UNDER_TARGET_CADENCE);d.assign(400,15000000);d[188]=210000000;assert(classify(d).kind==pacing::ISOLATED_TAIL);assert(!pacing::sustainedLoss(d.data(),d.size(),60));d=tail();assert(classify(d).kind==pacing::PERSISTENT&&classify(d).tail_quarters==4);std::fill(d.begin()+200,d.end(),25000000);assert(classify(d).kind==pacing::SCENE_SHIFT);d.assign(20,40000000);assert(!pacing::sustainedLoss(d.data(),d.size(),60));d.resize(60,40000000);assert(pacing::sustainedLoss(d.data(),d.size(),60));std::fill(d.end()-20,d.end(),10000000);assert(!pacing::sustainedLoss(d.data(),d.size(),60));d.assign(299,15000000);assert(classify(d).kind==pacing::UNKNOWN);}
static void paired(int scenario){uint32_t freq[]={300000,600000,900000,1200000};sfas_policy p{freq,4,0,3};sfas_config c{};sfas_config_default(&c,60,50);c.min_duration_ns=3'000'000'000ULL;auto t=std::unique_ptr<sfas_tuner,decltype(&sfas_tuner_destroy)>(sfas_tuner_create(&c,&p,1),sfas_tuner_destroy);assert(t);V bad=tail(45),good=tail(57);std::vector<unsigned> phases;std::vector<int> floors;unsigned step=0;for(;;){sfas_status st{};sfas_tuner_status(t.get(),&st);if(st.state!=SFAS_RUNNING)break;sfas_candidate k{};assert(!sfas_tuner_next(t.get(),&k));++step;phases.push_back(k.phase);floors.push_back(k.min_idx[0]);V d=k.min_idx[0]?good:bad;uint32_t mask=1;unsigned flags=SFAS_WIN_STEADY;uint64_t period=8333333;
 if(scenario==0&&step==5)mask=0; // no driver evidence on B2
 if(scenario==1&&step==4)d=tail(49); // still failing, but A no longer compares
 if(scenario==2&&step==5)d=tail(51); // B2 passes but the effect drifted
 if(scenario==3&&step==3)flags|=SFAS_WIN_HOT;
 if(scenario==4&&step==4)flags|=SFAS_WIN_ABORT;
 if(scenario==5&&step==4)period=16666666;
 if(scenario==6&&step==3)mask=2; // another policy's report cannot witness this test
 sfas_window w{d.data(),d.size(),flags,NAN,0,period,mask};assert(!sfas_tuner_submit(t.get(),k.ticket,&w));sfas_candidate next{};sfas_tuner_next(t.get(),&next);if(next.phase!=SFAS_RESTORE&&next.phase!=SFAS_HOLD)assert(sfas_tuner_submit(t.get(),k.ticket,&w)==SFAS_ESTALE);assert(step<9);}
 sfas_status st{};sfas_feedback f{};sfas_tuner_status(t.get(),&st);sfas_tuner_feedback(t.get(),&f);assert(!st.achieved&&!f.reproduced&&f.trials==1);assert(floors[0]==0&&floors[1]==0&&floors[2]==1);if(step>=4)assert(floors[3]==0&&phases[3]==SFAS_FLOOR_REFERENCE);if(step>=5)assert(floors[4]==1&&phases[4]==SFAS_FLOOR_REPEAT);if(scenario==0||scenario==6)assert(f.inconclusive==1&&st.stop==SFAS_STOP_NO_FLOOR_RESPONSE);if(scenario==1||scenario==5)assert(st.stop==SFAS_STOP_PACING_SHIFT);if(scenario==2)assert(f.rejected==1);if(scenario==3||scenario==4)assert(st.state==SFAS_ABORTED);}
int main(){temporal();for(int i=0;i<7;i++)paired(i);puts("PASS: temporal patterns, two independent short windows, and seven failed/interrupted A/B trials");}
