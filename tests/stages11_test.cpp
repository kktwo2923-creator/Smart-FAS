#include "../native/app/session.hpp"
#include <cassert>
#include <cstdio>
using namespace sf;
int main(){
    const int64_t ms=1000000,now=120*S;
    assert(writerClaim("state=game\nfas_pending=1\n",true));
    assert(writerClaim("fas_exclusive=1\n",true));
    assert(!writerClaim("state=game\nfas_effective=0\nfas_last_applied=1",true));
    assert(writerClaim("cpu_policy6=883200 1132800 1132800 active\n",false));
    assert(!writerClaim("state=game\ncpu_policy6=883200 1132800 0 idle\n",false));
    assert(!writerClaim("cpu_policy0=787200 1996800 537600 yielded\n",false));
    AppEvidence app;app.state="confirmed";app.at=now;app.pkg="com.example.game";app.generation=983;app.pid=717;
    TrackGate g;assert(g.bind(app,now)&&g.state==TrackState::identified);
    g.submit(now-1,now);assert(g.queueFresh&&g.state==TrackState::tracking&&!g.ready(true,now));
    g.submit(now-351*ms,now);assert(!g.queueFresh&&!g.ready(true,now));
    sfas_frame_batch b{};sfas_foreground f{};strcpy(f.pkg,app.pkg.c_str());strcpy(b.pkg,f.pkg);
    strcpy(b.layer,"surface #1");b.refresh_period_ns=6060606;b.last_present_ns=now;b.n=5;
    for(size_t i=0;i<b.n;i++)b.dt_ns[i]=6060606;
    f.frame_readable=1;f.gate=SFAS_GATE_OVERLAY;
    assert(g.presentation(b,f,now)&&g.intervals==5&&g.state==TrackState::tracking&&!g.ready(true,now));
    f.gate=SFAS_GATE_CLEAR; f.hud_passed=1;strcpy(f.hud_reason,"verified");
    assert(g.presentation(b,f,now)&&!g.ready(true,now));
    f.hud_enabled=1;assert(g.presentation(b,f,now));assert(!g.ready(false,now)&&g.ready(true,now));
    assert(g.state==TrackState::control_ready);
    Snap s;s.tracking=g;s.state="tuning";s.controlGate="clear";
    Live l{{"987-345",345,1},now,now,0,s.pack(),1};
    auto readback=[&](bool owner,int64_t t){return liveResult(l,true,t,owner);};
    assert(readback(true,now).find("\"effective\":false")!=Str::npos);
    l.applied=1;assert(readback(true,now).find("\"tracking_state\":\"effective\"")!=Str::npos);
    assert(readback(false,now).find("\"tracking_state\":\"effective\"")==Str::npos);
    assert(readback(true,now+2100*ms).find("\"tracking_state\":\"off\"")!=Str::npos);
    assert(!g.ready(true,now+251*ms));assert(!g.presentFresh);
    ++app.generation;assert(g.bind(app,now)&&!g.intervals&&!g.clear&&!g.queueFresh);
    assert(!g.bind(app,now+3*S)&&!g.pid&&g.state==TrackState::off);
    assert(g.bind(app,now));f.frame_readable=0;assert(!g.presentation(b,f,now));
    f.frame_readable=1;strcpy(f.hud_reason,"unknown_layer");assert(g.presentation(b,f,now)&&!g.ready(true,now));
    b.n=0;assert(!g.presentation(b,f,now));
    adapt::FastBudget fast;
    auto cycle=[&](int fps,int hz,std::initializer_list<int> beats){
        b.n=0;b.refresh_period_ns=1000000000/hz;
        for(int i:beats){auto dt=b.refresh_period_ns*i;b.dt_ns[b.n++]=dt;b.last_present_ns+=dt;}
        return fast.feed(b,fps,0,b.last_present_ns);
    };
    assert(!cycle(165,165,{1,1,1,1,1}));assert(cycle(165,165,{3}));assert(fast.reason=="single");
    fast.clear();assert(!cycle(165,165,{1,2,1}));assert(cycle(165,165,{1,2}));assert(fast.reason=="five");
    fast.clear();for(int i=0;i<18;i++)assert(!cycle(60,165,{3,3,3,2}));
    for(int i=0;i<12;i++)assert(!cycle(90,120,{1,1,2}));
    for(int i=0;i<12;i++)assert(!cycle(120,165,{1,1,2,1,1,2,1,2}));
    assert(!fast.feed(b,120,0,b.last_present_ns+251*ms)&&fast.count==0);
    puts("PASS identity, overlay tracking, no queue-only control, freshness, readback, 1/5-frame thresholds");
}
