#include "../native/app/rescue.hpp"
#include <cmath>
#include <cassert>
#include <iostream>
using namespace sf::adapt;
int main(){
    RescueReview r;Pulse base{50,.4,25e6,20e6,0,false};
    auto begin=[&](){r.start(base,0,1,120,1000*ms,1550*ms);};
    auto add=[&](int stride,bool proof,int m=0,int gear=120){
        sfas_frame_batch b{};b.n=16;b.last_present_ns=(1000+16*stride)*ms;
        for(auto &x:b.dt_ns)x=stride*ms;
        r.add(b,m,gear,proof);
    };
    begin();add(16,true);r.finish(true);assert(r.result=="improved"&&r.improved==1&&r.evaluated==1);
    begin();add(20,true);r.finish(true);assert(r.result=="neutral"&&!r.blocked()&&r.evaluated==2);
    begin();add(16,false);r.finish(true);assert(r.result=="unconfirmed"&&r.evaluated==2&&r.blocked());
    r={};begin();add(16,true,1);r.finish(true);assert(r.result=="unconfirmed");
    r={};begin();add(16,true,0,90);r.finish(true);assert(r.result=="unconfirmed");
    r={};begin();add(16,true);r.finish(false);assert(r.result=="unconfirmed");
    r={};begin();add(10,true);r.finish(true);assert(r.result=="unconfirmed");
    r={};begin();add(16,true);add(16,true);r.finish(true);assert(r.result=="unconfirmed");
    std::cout<<"PASS rescue counted only inside verified lift, suppression after two misses\n";
}
