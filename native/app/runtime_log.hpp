#pragma once
#include "common.hpp"
#include <tuple>

namespace sf {
constexpr size_t logFileMax=64*1024, logTailMax=100;
inline int64_t bootNs(){timespec t{};if(clock_gettime(CLOCK_BOOTTIME,&t))return 0;return int64_t(t.tv_sec)*1000000000+t.tv_nsec;}
inline int64_t epochMs(){timespec t{};if(clock_gettime(CLOCK_REALTIME,&t)||t.tv_sec<946684800)return 0;return int64_t(t.tv_sec)*1000+t.tv_nsec/1000000;}
inline Str plain(const Str &s,size_t cap=200){
    Str r;for(unsigned char c:s) {if(r.size()>=cap)break;r+=c>=32&&c<127?char(c):' ';}return trim(r);
}
struct RunEvent {
    Str kind,pkg,state,phase,reason,detail,id;
    double avg=NAN,low=NAN;
    unsigned applied=0;
    bool active=false;
};
inline std::optional<Str> privateRead(const Str &path,size_t max) {
    const int fd=open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return {};
    struct stat st{};Str s;char b[2048];bool good=fstat(fd,&st)==0&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&!(st.st_mode&0077);
    while(good){const auto n=::read(fd,b,sizeof b);if(n<0&&errno==EINTR)continue;if(!n)break;
        if(n<0||s.size()+size_t(n)>max){good=false;break;}s.append(b,size_t(n));}
    close(fd);if(!good)return {};return s;
}
inline bool asciiNum(const Str &s){
    if(s=="null")return true;
    const auto dot=s.find('.');
    return dot!=Str::npos&&dot>=1&&dot<=8&&s.size()==dot+4&&(dot==1||s.front()!='0')&&
           digits(s.substr(0,dot))&&digits(s.substr(dot+1));
}
inline bool eventKind(const Str &s){
    const char *const names[]={"service_started","service_stopped","mode_changed","waiting","session_begin","observe_ready",
       "cpu_applied","window","holding","cue","session_end","recovery","game_identity","frame_wait","assist","gear","guard","rescue","tracking","control_ready","fast_release","rebase"};
    for(auto n:names)if(s==n)return true;
    return false;
}
struct Journal {
    Str dir;
    explicit Journal(Str d):dir(std::move(d)){}
    void put(const RunEvent &e) const noexcept {
      try {
        if(!eventKind(e.kind))return;
        const Str path=dir+"/events.tsv";
        const Str row="\n"+std::to_string(epochMs())+'\t'+e.kind+'\t'+(pkgok(e.pkg)?e.pkg:"")+'\t'+plain(e.state,30)+'\t'+
          plain(e.phase,40)+'\t'+plain(e.reason,120)+'\t'+num(e.avg)+'\t'+num(e.low)+'\t'+(e.active?"1":"0")+'\t'+
          std::to_string(e.applied)+'\t'+plain(e.detail,256)+'\t'+plain(e.id,80)+'\n';
        int fd=open(path.c_str(),O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
        if(fd<0)return;
        struct stat st{};
        if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&0077)){close(fd);return;}
        if(uint64_t(st.st_size)+row.size()>logFileMax){
            close(fd);
            if(rename(path.c_str(),(path+".1").c_str()))return;
            fd=open(path.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_APPEND|O_CLOEXEC|O_NOFOLLOW,0600);
            if(fd<0)return;
        }
        (void)allwrite(fd,row);
        close(fd);
      } catch(...) { /* logs must not change CPU control */ }
    }
    static Str record(const Str &line){
        std::array<Str,12> f;
        if(line.empty()||line.size()>1000)return {};
        size_t a=0;
        for(size_t i=0;i<f.size();i++){
            const auto b=line.find('\t',a);
            if((b==Str::npos)!=(i+1==f.size()))return {};
            f[i]=line.substr(a,b==Str::npos?b:b-a);a=b+1;
        }
        const auto t=integer(f[0]),n=integer(f[9]);
        if(!t||*t<0||*t>9007199254740991LL||!eventKind(f[1])||(!f[2].empty()&&!pkgok(f[2]))||
           !asciiNum(f[6])||!asciiNum(f[7])||(f[8]!="0"&&f[8]!="1")||!n||*n<0||*n>32)return {};
        Str x="{\"time_ms\":"+(*t?std::to_string(*t):"null")+",\"event\":"+json(f[1])+",\"package\":"+json(f[2])+
            ",\"state\":"+json(plain(f[3],30))+",\"phase\":"+json(plain(f[4],40))+",\"reason\":"+json(plain(f[5],120))+
            ",\"avg_fps\":"+f[6]+",\"low1_fps\":"+f[7]+",\"active\":"+(f[8]=="1"?"true":"false")+
            ",\"limit_count\":"+std::to_string(*n)+",\"detail\":"+json(plain(f[10],256))+",\"session_id\":"+json(plain(f[11],80))+"}";
        return x;
    }
    Str logs() const {
        std::vector<Str> rows;bool have=false;
        for(const auto *name:{"/events.tsv.1","/events.tsv"}){
            const auto s=privateRead(dir+name,logFileMax);
            if(!s)continue;
            have=true;
            size_t a=0;
            for(;;){const auto b=s->find('\n',a);if(b==Str::npos)break;
                Str r=record(s->substr(a,b-a));a=b+1;if(!r.empty())rows.push_back(std::move(r));}
        }
        Str out=Str("{\"available\":")+(have?"true":"false")+",\"events\":[";
        const size_t a=rows.size()>logTailMax?rows.size()-logTailMax:0;
        for(size_t i=a;i<rows.size();++i){if(i!=a)out+=',';out+=rows[i];}
        return out+"]}";
    }
};
} // sf
