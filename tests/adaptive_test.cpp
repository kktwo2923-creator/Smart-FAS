#include "../native/app/adaptive.hpp"
#include <cassert>
#include <iostream>
using namespace sf;
using namespace sf::adapt;
static Pulse regular(int rate, int n=45) {
    std::vector<uint64_t> d(n,uint64_t(std::llround(1e9/rate)));
    return describe(d,8333333);
}
int main(){
    const auto a=regular(60),b=regular(120);
    assert(a.cadence==60&&b.cadence==120);
    Gear g(165,5); int64_t now=2000000000;
    for(int i=0;i<4;++i){now+=400000000; assert(!g.update(a,now,false));}
    assert(g.target==165);
    for(int i=0;i<9;++i){now+=400000000;g.update(a,now,true);}
    assert(g.target==60&&g.changes==1);
    for(int i=0;i<4;++i){now+=400000000;g.update(b,now,false);}
    assert(g.target==120&&g.changes==2);
    Gear low(165,90);for(int i=0;i<14;++i){now+=400000000;low.update(a,now,true);}assert(low.target==165);
    std::vector<uint64_t> uneven(50,16666667);
    for(size_t i=0;i<50;i+=2){uneven[i]=6000000;uneven[i+1]=27333334;}
    assert(!describe(uneven,8333333).cadence);
    // 60 fps on a 165 Hz panel is normally 3/3/3/2 vsync, not 2.75 every frame.
    std::vector<uint64_t> menu,bursts;
    for(unsigned i=0;i<24;++i){menu.push_back((i%4==3?2:3)*6060606ULL);bursts.push_back((i<6?2:3)*6060606ULL);}
    assert(describe(menu,6060606).cadence==60);
    assert(!describe(bursts,6060606).cadence);
    const auto slow=describe(uneven,8333333);
    for(int i=0;i<30;++i){now+=400000000;g.update(slow,now,true);}assert(g.target==120);
    for(int i=0;i<12;++i){now+=400000000;g.update(i%2?b:a,now,true);}assert(g.target==120);
    Leader l;
    for(int i=0;i<10;++i)l.feed({50,50});
    assert(l.index==-1);
    for(int i=0;i<4;i++)l.feed({80,20});
    assert(l.index==0);
    l.feed({5,95});
    assert(l.index==0);
    for(int i=0;i<10;++i)l.feed({5,95});
    assert(l.index==1);
    l.feed({0,0});
    assert(l.index==-1);
    std::vector<Domain> v={{0,{100,200,300,400,500},{0},{0},{100,500}}, {6,{100,200,300,400,500},{6},{6},{100,500}}};
    Control ctl; std::vector<Pair> snap={{100,500},{100,500}};
    auto step=[&](Pulse p,bool hot=false,bool seen=true){
        now+=400000000;
        auto pick=ctl.decide(p,120,55,0,1,0.4,hot?0:200,seen,now,v,snap);
        if(pick.index>=0)snap[pick.index]=pick.pair;
        return pick.action;
    };
    for(int i=0;i<5;++i)assert(step(a)!="rescue"); // fixed 60 at 120
    for(int i=0;i<12;++i)step(b);
    assert(snap[0].hi<500&&snap[1].hi==500);
    for(int i=0;i<2;++i)step(slow);
    assert(snap[0].hi==500);
    for(int i=0;i<5;++i)assert(step(slow,true)!="rescue");
    bool lifted=false;
    for(int i=0;i<5;++i)if(step(slow)=="rescue"){lifted=true;break;}
    assert(lifted&&snap[1].lo==300&&ctl.inPulse());
    step(b);step(b);
    assert(!ctl.inPulse()&&snap[1].lo==100);
    for(int i=0;i<8;++i)assert(step(b)!="ease");
    assert(step(slow)!="rescue");
    for(int i=0;i<12;++i)step(b);
    assert(snap[0].hi==400);
    Pid pid;for(int i=0;i<90;++i){auto r=pid.feed(2.,.3);
    assert(r<=1&&r>=-1);}
    for(int i=0;i<5;++i)pid.feed(-.5,.3);
    assert(pid.output<0);
    std::cout<<"PASS cadence lock/re-entry, no false gear, CPCS, PID, bounded restore and rescue\n";
}
