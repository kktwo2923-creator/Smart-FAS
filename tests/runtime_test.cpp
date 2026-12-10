#include "../native/app/live.hpp"
#include "../native/app/cue.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace sf;
static void history(const Str &d) {
    Journal j{d};
    assert(j.logs()=="{\"available\":false,\"events\":[]}");
    RunEvent e{"session_begin","com.example.game","tuning","baseline","", "a\tb\n\"", "123-456",NAN,NAN,0,false};
    j.put(e);auto first=j.logs();assert(first.find("\"event\":\"session_begin\"")!=Str::npos);
    assert(first.find("\"detail\":\"a b \\\"\"")!=Str::npos);
    e.kind="cpu_applied";e.active=true;e.applied=2;e.avg=60.25;e.low=55;
    for(int i=0;i<1000;++i){e.detail="marker-"+std::to_string(i)+" "+Str(220,'x');j.put(e);}
    assert(std::filesystem::file_size(d+"/events.tsv")<=logFileMax);
    assert(std::filesystem::file_size(d+"/events.tsv.1")<=logFileMax);
    auto measured=j.logs();
    assert(measured.find("marker-999 ")!=Str::npos&&measured.find("marker-999 ")>measured.find("marker-950 "));
    assert(measured.find("marker-899 ")==Str::npos&&measured.find("marker-900 ")!=Str::npos);
    assert(measured.find("\"avg_fps\":60.250")!=Str::npos);
    const auto file=d+"/events.tsv";int fd=open(file.c_str(),O_WRONLY|O_APPEND|O_CLOEXEC);assert(fd>=0);
    assert(allwrite(fd,"1750000000000\twindow\tcom.example.game\ttuning\tbaseline\tbad\t01.000\tnull\t0\t0\tbad\t1\npartial"));
    close(fd);assert(j.logs()==measured);
    assert(!privateRead(d+"/not_there",2048));
    std::filesystem::create_symlink(file,d+"/alias");assert(!privateRead(d+"/alias",logFileMax));
    std::cout<<"PASS log order, 100 records, rotation, tampered/partial row, private files\n";
}
static void live() {
    Live x{{"1000-11",getpid(),procStart(getpid()).value_or(0)},10000000000LL,9995000000LL,2,"{\"state\":\"tuning\"}",43};
    assert(x.worker.start>0&&safeId(x.worker.id));
    auto y=parseLive(wrapper(x));assert(y&&y->worker.start==x.worker.start&&y->limitsTag==43&&y->applied==2);
    const auto good=liveResult(y,true,10000000000LL,true);
    assert(good.find("\"effective\":true")!=Str::npos);
    assert(liveResult(y,true,10000000000LL,false).find("\"effective\":null")!=Str::npos);
    assert(liveResult(y,true,12000000000LL,true).find("\"effective\":true")==Str::npos);
    assert(liveResult(y,true,16000000000LL,true).find("\"state\":\"stale\"")!=Str::npos);
    assert(liveResult(y,false,10000000000LL,true).find("\"service_alive\":false")!=Str::npos);
    x.applied=0;x.confirmedNs=0;assert(liveResult(x,true,10000000001LL,false).find("\"effective\":false")!=Str::npos);
    x.applied=33;assert(!parseLive(wrapper(x)));x.applied=0;x.snapshot="{\"bad\":\ntrue}";assert(!parseLive(wrapper(x)));
    std::vector<Bound> p{{6,{100,500},{100,350}}};auto a=limitsTag(p);p[0].last.hi=349;assert(a!=limitsTag(p));
    CueBudget b;b.foreground("com.example.game");assert(b.take("com.example.game",1000000000));
    assert(!b.take("com.example.game",20000000000LL));
    b.foreground("com.other.game");assert(b.take("com.other.game",20000000000LL));b.foreground("");b.foreground("com.other.game");
    assert(!b.take("com.other.game",21000000000LL)&&b.take("com.other.game",33000000000LL));
    std::cout<<"PASS identity and freshness, bounds fingerprint, foreground-edge and rate-limit\n";
}
int main(){umask(0077);char d[]="/tmp/sfas-runtime-XXXXXX";assert(mkdtemp(d));history(d);live();std::filesystem::remove_all(d);}
