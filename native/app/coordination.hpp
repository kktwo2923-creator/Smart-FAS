#pragma once
#include "common.hpp"
namespace sf {
// Other schedulers' records may veto a proposal, never grant one. A process
// name or a 'game' label alone says nothing about frequency ownership.
inline bool writerClaim(const Str &text,bool soc){
    Lines lines(text); Str line;
    while(std::getline(lines,line)){
        if(soc){
            if(line=="fas_effective=1"||line=="fas_pending=1"||line=="fas_exclusive=1"||line=="handoff_pending=1")return true;
        }else if(line.compare(0,10,"cpu_policy")==0){
            const auto split=line.find('=');
            if(split==Str::npos||!digits(line.substr(10,split-10)))continue;
            Lines data(line.substr(split+1));Str low,high,cap,state;
            if(data>>low>>high>>cap>>state && state=="active" && digits(low)&&digits(high)&&digits(cap))return true;
        }
    }
    return false;
}
inline bool recentClaim(const char *path,bool soc){
    const int fd=open(path,O_RDONLY|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return false;
    struct stat s{};const auto now=time(nullptr);char buf[8192];
    bool ok=!fstat(fd,&s)&&S_ISREG(s.st_mode)&&s.st_uid==0&&!(s.st_mode&0022)&&s.st_size>0&&s.st_size<off_t(sizeof buf)&&
        s.st_mtime<=now&&now-s.st_mtime<=5;
    const ssize_t n=ok?::read(fd,buf,sizeof buf):-1;close(fd);
    return n>0&&n==s.st_size&&writerClaim(Str(buf,size_t(n)),soc);
}
inline bool competingWriter(){
    return recentClaim("/dev/soc_freqcap/status",true)||
        recentClaim("/data/adb/modules/powerd_freqcap/run/status",false);
}
}
