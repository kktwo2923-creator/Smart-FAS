#include "../native/app/adaptive.hpp"
#include <cassert>
#include <iostream>
using namespace sf;
using namespace sf::adapt;
static std::vector<uint64_t> pattern(unsigned fps,unsigned hz,unsigned count,unsigned phase=0){
    std::vector<uint64_t> d;const auto tick=std::llround(1.e9/hz);
    for(auto k=phase;k<count+phase;++k)d.push_back(((k+1)*hz/fps-k*hz/fps)*tick);
    return d;
}
static std::vector<Domain> v={{0,{100,200,300,350,400,430,450,480,500},{0},{0},{100,500}}, {6,{100,200,300,400,500},{6},{6},{100,500}}};
static int steps(Pulse p,int target,const Options &opt={},int manual=5,int64_t period=8333333){
    Control c;std::vector<Pair> snap={v[0].base,v[1].base};int count=0;
    for(int i=0;i<75;++i){
        auto pick=c.decide(p,target,manual,0,1,.4,200,true,(10000+400*i)*ms,v,snap,opt,period);
        if(pick.index>=0){snap[pick.index]=pick.pair;if(pick.action=="ease")++count;}
    }
    return count;
}
int main(){
    const auto norm=describe(pattern(60,120,24),8333333);
    assert(steps(norm,60)==3);
    Options opt;opt.autoLow=true;
    for(auto [hz,fps]:std::vector<std::pair<int,int>>{{120,90},{165,60},{165,120},{144,60}}){
        int64_t ns=std::llround(1e9/hz);
        auto d=pattern(fps,hz,fps*2/5);
        auto p=describe(d,ns);assert(p.cadence==fps&&p.fractional);
        assert(steps(p,fps,opt,5,ns)==3);
        assert(steps(p,fps,Options{},fps,ns)==0); // strict manual low is not overwritten
        std::sort(d.begin(),d.end());auto bad=describe(d,ns);
        assert(!bad.cadence && steps(bad,fps,opt,5,ns)==0);
    }
    auto g=goals(60,5,8341675,Options{});
    assert(pacing::targetsMet(59.94,59.93,g.avg,g.low)&&!pacing::targetsMet(59.94,59.93,60,5));
    assert(!pacing::targetsMet(59.89,57,g.avg,g.low));
    assert(goals(90,75,8333333,Options{}).low==75);
    assert(goals(90,75,8333333,opt).low==59);
    assert(goals(60,5,6060606,opt).low==48);
    assert(goals(120,5,6060606,opt).low==81);
    assert(goals(165,5,6060606,opt).low==132);
    assert(steps(describe(std::vector<uint64_t>(24,16683350),8341675),60,opt,5,8341675)==3);
    opt.style="safe";assert(steps(norm,60,opt)==1);
    opt.style="sport";assert(steps(norm,60,opt)==1);
    opt.trimPm=10;assert(goals(60,5,8333333,opt).avg==60);
    opt.marginX10=30;opt.trimPm=-50;assert(goals(60,5,8333333,opt).avg==57);
    for(int f=15;f<=240;++f)for(int m=0;m<=30;m++){
        opt.marginX10=m;double prev=0;
        for(int t=-50;t<=10;++t){
            opt.trimPm=t;const auto x=goals(f,5,4166667,opt);
            assert(x.avg>=f*.95-1e-6 && x.avg<=f && x.avg>=prev && x.low>=5 && x.low<=x.avg);prev=x.avg;
        }
    }
    std::cout<<"PASS cadence gates, strict manual low, 427366 adaptive goal cases, styles, ramp and rollback\n";
}
