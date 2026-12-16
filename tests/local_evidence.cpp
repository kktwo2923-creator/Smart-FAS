// Standalone, Android only: own TID accounting, read-only SoC topology and
// libgui ELF metadata. No perf_event, no attach, no write, no target PID input.
#include "../native/app/residency.hpp"
#include <cassert>
#include <iostream>
#include <thread>
#include <atomic>
using namespace sf;
extern "C" int queue_symbol_present(void);
int main(){
    Device dev;std::vector<Domain> domains;
    if(!dev.topo()||!getDomains(dev,domains)){puts("topology unavailable");return 2;}
    auto n=adapt::primeDomain(dev.t,domains);
    std::cout<<"domains="<<domains.size()<<" prime_policy="<<(n<0?-1:int(domains[n].id))<<"\n";
    auto start=procStart(getpid()); if(!start)return 3;
    std::vector<int64_t> times;
    for(unsigned k=0;k<25;++k){
        adapt::Tasks tasks;auto before=mono();
        if(!adapt::Residency::scan(getpid(),*start,domains,tasks))return 4;
        times.push_back(mono()-before);assert(tasks.size()==1);
    }
    std::sort(times.begin(),times.end());
    std::cout<<"self_1_thread_scans="<<times.size()<<" median_us="<<times[12]/1000<<" max_us="<<times.back()/1000<<"\n";
    std::atomic<bool> stop{false};std::vector<std::thread> threads;
    for(int i=0;i<95;++i)threads.emplace_back([&](){while(!stop.load())usleep(50000);});
    usleep(30000);times.clear();unsigned rejected=0;
    for(unsigned k=0;k<25;++k){
        adapt::Tasks tasks;auto before=mono();
        bool pass=adapt::Residency::scan(getpid(),*start,domains,tasks);
        times.push_back(mono()-before);if(!pass||tasks.size()!=96)++rejected;
    }
    stop.store(true);for(auto &t:threads)t.join();
    std::sort(times.begin(),times.end());
    std::cout<<"self_96_thread_scans="<<times.size()<<" median_us="<<times[12]/1000<<" max_us="<<times.back()/1000<<" rejected="<<rejected<<"\n";
    int rc=queue_symbol_present();std::cout<<"libgui_submit_entry="<<(rc?"unavailable":"present")<<"; attach=not_tested; cpufreq_writes=0\n";
    return rc;
}
