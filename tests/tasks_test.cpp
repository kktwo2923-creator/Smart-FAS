#include "../native/app/residency.hpp"
#include <cassert>
#include <iostream>
using namespace sf;
using namespace sf::adapt;
int main(){
    Residency r;Tasks x={{7,{1,{10,20}}},{8,{2,{20,30}}}};
    const Counts no={0,0};
    assert(r.feed(x,2,1000*ms,100)==no);
    x.at(7).ticks={20,25};x.at(8).ticks={21,29};
    assert(r.feed(x,2,1500*ms,100)==no); // good thread may not hide a reset
    x.at(7).ticks={25,26};x.at(8).ticks={27,30};
    assert(r.feed(x,2,2000*ms,100)==no); // reset requires another seed
    x.at(7).ticks={28,26};x.at(8).ticks={31,31};
    assert(r.feed(x,2,2500*ms,100)==Counts({7,1}));
    const std::vector<Domain> v={{0,{100,200,300},{0,1},{0,1},{100,300}},{6,{200,300,400},{6},{6},{200,400}}};
    Counts a,b,c;uint64_t l1=0,l2=0,l3=0;
    assert(readTicks("cpu0\n100 5\n200 10\ncpu6\n300 2\n",v,a,&l1));
    assert(readTicks("cpu0\n100\t7\n200 12\ncpu6\n300 4\n",v,b,&l2));
    assert(readTicks("cpu0\n110 8\n200 17\ncpu6\n300 5\n",v,c,&l3));
    assert(l1&&l1==l2&&l3!=l2);
    r={};assert(r.feed({{13,{8,a,l1}}},2,1000*ms,100)==no);
    assert(r.feed({{13,{8,b,l2}}},2,1600*ms,100)==Counts({4,2}));
    assert(r.feed({{13,{8,c,l3}}},2,2200*ms,100)==no);
    assert(r.feed({{13,{8,c,l3}}},2,2300*ms,100)==no);
    assert(!readTicks("cpu0\n100 5\n100 10\ncpu6\n300 2\n",v,a));
    std::cout<<"PASS TID layout fingerprints and invalid increments reject entire batch\n";
}
