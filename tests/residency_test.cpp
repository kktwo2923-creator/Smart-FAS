#include "../native/app/assist.hpp"
#include <cassert>
#include <iostream>
using namespace sf;
using namespace sf::adapt;
int main(){
    const std::vector<Domain> v={{0,{100,200,300},{0,1},{0,1},{100,300}},{6,{200,300,400},{6},{6},{200,400}}};
    Counts totals;
    assert(readTicks("cpu6\n200 5\n300 8\ncpu0\n100 7\n200 9\n",v,totals));
    assert(totals==Counts({16,13}));
    for(auto bad:{"cpu0\n100 3", "cpu0\n100 -1\ncpu6\n200 5", "cpu6\n200 9\ncpu0", "cpu0\n100 2\ncpu1\n100 2\ncpu6\n200 8", "cpu6\n200 18446744073709551615\n300 1\ncpu0\n100 1","cpu0\n100 8\ncpu8\n300 4"})assert(!readTicks(bad,v,totals));
    Residency r;Tasks x={{7,{1,{50,10}}},{8,{2,{10,9}}}};
    assert(r.feed(x,2,1000*ms,100)==Counts({0,0}));
    x.at(7)={1,{60,15}};x.at(8)={3,{11,12}}; // TID reused, no delta
    assert(r.feed(x,2,1500*ms,100)==Counts({10,5}));
    x.at(7)={1,{2,45}};x.at(8)={3,{800,30}}; // reset and impossible jump
    assert(r.feed(x,2,2000*ms,100)==Counts({0,0}));
    x.at(7)={1,{37,46}};
    assert(r.feed(x,2,4000*ms,100)==Counts({0,0}));
    sfas_probe_cpu_info cpus[3]{};sfas_topology topo{};topo.cpus=cpus;topo.cpu_count=3;
    cpus[0].cpu=0;cpus[1].cpu=1;cpus[2].cpu=6;
    cpus[0].capacity.value=cpus[1].capacity.value=762;cpus[2].capacity.value=1024;
    assert(primeDomain(&topo,v)==1);cpus[2].capacity.value=762;assert(primeDomain(&topo,v)==-1);
    cpus[2].capacity.status=SFAS_PROBE_UNAVAILABLE;assert(primeDomain(&topo,v)==-1);
    SubmitRate rate;Stats a; a.features=4; sfas_frame_batch b{};sfas_queue_sample q{};
    auto tick=[&](int i,unsigned increment){q.count+=increment;q.last_ns=uint64_t(i)*400*ms;b.n=24;b.last_present_ns=q.last_ns;rate.feed(q,b.last_present_ns,b,a);};
    tick(1,10);tick(2,24);tick(3,24);assert(a.match&&*a.match&&a.submit==60);
    tick(4,48);tick(5,48);assert(a.match&&!*a.match&&a.submit==120);
    tick(6,0);q.last_ns=1;rate.feed(q,2800*ms,b,a);assert(!a.match&&std::isnan(a.submit));
    const auto json=a.pack();assert(json.find("\"submit_match\":null")!=Str::npos);
    std::cout<<"PASS residency deltas, task generations, capacity and independent submission rate\n";
}
