#pragma once
#include "bounds.hpp"
#include "runtime_log.hpp"

namespace sf {
constexpr const char *liveDir="/dev/ktwo_smartfas";
constexpr int64_t reportTtl=5000000000LL, controlTtl=2000000000LL;
inline bool setupLive(const Str &path) {
    if(mkdir(path.c_str(),0700)!=0 && errno!=EEXIST)return false;
    struct stat st{};
    return !lstat(path.c_str(),&st)&&S_ISDIR(st.st_mode)&&st.st_uid==geteuid()&&!(st.st_mode&0077);
}
struct Worker {
    Str id;
    pid_t pid=0;
    uint64_t start=0;
};
inline std::optional<uint64_t> procStart(pid_t pid){
    if(pid<=0)return {};
    Str s=read("/proc/"+std::to_string(pid)+"/stat",4096);
    auto end=s.rfind(") ");if(end==Str::npos)return {};
    Lines l(s.substr(end+2));Str field;
    for(int i=3;i<=22;i++)if(!(l>>field))return {};
    if(field.empty()||!digits(field))return {};
    auto n=integer(field);if(!n||*n<=0)return {};
    return uint64_t(*n);
}
inline bool safeId(const Str &s){return !s.empty()&&s.size()<=80&&s.find_first_not_of("0123456789-")==Str::npos;}
struct Live {
    Worker worker;
    int64_t statusNs=0,confirmedNs=0;
    unsigned applied=0;
    Str snapshot;
    uint64_t limitsTag=0;
};
inline uint64_t limitsTag(const std::vector<Bound> &v) {
    uint64_t hash=14695981039346656037ULL;
    for(const auto &b:v)for(auto n:{uint64_t(b.id),uint64_t(b.base.lo),uint64_t(b.base.hi),uint64_t(b.last.lo),uint64_t(b.last.hi),
                                  b.nodes[0].dev,b.nodes[0].ino,b.nodes[1].dev,b.nodes[1].ino}){
        hash^=n;hash*=1099511628211ULL;
    }
    return hash;
}
inline Str wrapper(const Live &x) {
    return x.worker.id+' '+std::to_string(x.worker.pid)+' '+std::to_string(x.worker.start)+' '+std::to_string(x.statusNs)+' '+
       std::to_string(x.confirmedNs)+' '+std::to_string(x.applied)+' '+std::to_string(x.limitsTag)+'\n'+x.snapshot+'\n';
}
inline std::optional<Live> parseLive(const Str &s) {
    size_t split=s.find('\n');if(split==Str::npos)return {};
    Lines in(s.substr(0,split));Live x;Str extra;
    if(!(in>>x.worker.id>>x.worker.pid>>x.worker.start>>x.statusNs>>x.confirmedNs>>x.applied>>x.limitsTag)||(in>>extra)||
       !safeId(x.worker.id)||x.worker.pid<=0||!x.worker.start||x.statusNs<=0||x.confirmedNs<0||x.confirmedNs>x.statusNs||x.applied>32)return {};
    x.snapshot=trim(s.substr(split+1));
    if(x.snapshot.size()<2||x.snapshot[0]!='{'||x.snapshot.back()!='}'||x.snapshot.find_first_of("\r\n\0",0,3)!=Str::npos)return {};
    return x;
}
inline Str liveResult(const std::optional<Live> &x,bool alive,int64_t now,bool owned) {
    if(!x)return "{\"state\":\"not_started\",\"service_alive\":null,\"status_age_ms\":null,\"effective\":null,\"applied_bound_count\":null}";
    if(!alive)return "{\"state\":\"not_started\",\"service_alive\":false,\"status_age_ms\":null,\"effective\":false,\"applied_bound_count\":null}";
    if(now<x->statusNs||now-x->statusNs>reportTtl)return "{\"state\":\"stale\",\"service_alive\":true,\"status_age_ms\":"+
        (now>=x->statusNs?std::to_string((now-x->statusNs)/1000000):"null")+",\"effective\":null,\"applied_bound_count\":null}";
    const bool fresh=x->confirmedNs>0&&now>=x->confirmedNs&&now-x->confirmedNs<=controlTtl;
    Str out=x->snapshot.substr(0,x->snapshot.size()-1);
    const auto age=now-x->statusNs;
    const auto replace=[&](const Str &a,const Str &b){const auto at=out.find(a);if(at!=Str::npos)out.replace(at,a.size(),b);};
    // Freshness flags are collection-time evidence, not indefinite leases.
    if(age>350000000)replace("\"queue_fresh\":true","\"queue_fresh\":false");
    if(age>250000000)replace("\"present_fresh\":true","\"present_fresh\":false");
    if(age>controlTtl){
        replace("\"present_fresh\":true","\"present_fresh\":false");
        replace("\"queue_fresh\":true","\"queue_fresh\":false");
        for(auto stage:{"control_ready","tracking","identified"})
            replace(Str("\"tracking_state\":\"")+stage+"\"","\"tracking_state\":\"off\"");
    }else if(x->applied&&fresh&&owned){
        // Only the read side, after independent inode/value + owner checks,
        // may advertise an effective limit. Never trust a cached transition.
        for(auto stage:{"control_ready","tracking"})
            replace(Str("\"tracking_state\":\"")+stage+"\"","\"tracking_state\":\"effective\"");
    }else if(x->applied){
        replace("\"tracking_state\":\"control_ready\"","\"tracking_state\":\"tracking\"");
    }
    return out+",\"service_alive\":true,\"status_age_ms\":"+std::to_string((now-x->statusNs)/1000000)+
        ",\"effective\":"+(x->applied?(fresh&&owned?"true":"null"):"false")+",\"applied_bound_count\":"+
        (x->applied&&(!fresh||!owned)?"null":std::to_string(x->applied))+"}";
}
inline bool workerMatches(const Worker &w,const Str &moduleBin){
    if(!w.start||procStart(w.pid)!=w.start)return false;
    const Str base="/proc/"+std::to_string(w.pid);
    char dest[512];auto n=readlink((base+"/exe").c_str(),dest,sizeof dest);
    if(n<=0||size_t(n)>=sizeof dest||Str(dest,size_t(n))!=moduleBin)return false;
    struct stat file{},running{};
    if(lstat(moduleBin.c_str(),&file)||!S_ISREG(file.st_mode)||stat((base+"/exe").c_str(),&running)||
       file.st_dev!=running.st_dev||file.st_ino!=running.st_ino)return false;
    auto cmd=read(base+"/cmdline",1024);
    return cmd==moduleBin+Str("\0run\0",5) && procStart(w.pid)==w.start;
}
inline bool checkOwned(Ledger &l,unsigned expected,uint64_t tag){
    if(!expected||l.load()!=Ledger::LOADED||l.in!=-1)return false;
    unsigned verified=0;
    for(const auto &p:l.v)verified+=(p.base.lo!=p.last.lo)+(p.base.hi!=p.last.hi);
    if(verified!=expected||limitsTag(l.v)!=tag||!l.validNow())return false;
    // Reject an in-flight/replaced record while status sampled the nodes.
    return l.load()==Ledger::LOADED&&l.in==-1&&limitsTag(l.v)==tag;
}
inline bool checkOwned(const Str &home,unsigned expected,uint64_t tag){
    if(!expected)return false;
    SysIo io;
    Ledger l(io,home+"/owned",read("/proc/sys/kernel/random/boot_id"));
    return checkOwned(l,expected,tag);
}
} // sf
