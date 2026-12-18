#pragma once
#include "live.hpp"
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <dirent.h>

namespace sf {
// Only the exact, superseded Smart FAS worker may be asked to exit. Lock
// owner, process generation, exact argv, executable and uid must all agree.
inline bool holdsLock(pid_t pid,const Str& lock){
    struct stat st{};
    if(lstat(lock.c_str(),&st)||!S_ISREG(st.st_mode)||st.st_nlink!=1||st.st_uid!=geteuid()||(st.st_mode&0077))return false;
    const Str root="/proc/"+std::to_string(pid)+"/";
    DIR *dir=opendir((root+"fd").c_str());if(!dir)return false;
    bool ok=false;unsigned seen=0;
    while(auto *entry=readdir(dir)){
        if(++seen>512)break;
        const Str n=entry->d_name;if(!digits(n))continue;
        struct stat fd{};
        if(stat((root+"fd/"+n).c_str(),&fd)||fd.st_dev!=st.st_dev||fd.st_ino!=st.st_ino)continue;
        Lines rows(read(root+"fdinfo/"+n,8192));Str line;
        while(std::getline(rows,line)){
            int owner=0;unsigned maj=0,min=0;unsigned long long ino=0;
            if(std::sscanf(line.c_str(),"lock: %*u: FLOCK ADVISORY WRITE %d %x:%x:%llu",&owner,&maj,&min,&ino)==4&&
               owner==pid&&ino==st.st_ino&&maj==major(st.st_dev)&&min==minor(st.st_dev)){ok=true;break;}
        }
        if(ok)break;
    }
    closedir(dir);return ok;
}
inline bool obsolete(const Worker &w,const Str &bin,const Str &lock){
    if(w.pid<2||w.pid==getpid()||!w.start||procStart(w.pid)!=w.start)return false;
    const Str base="/proc/"+std::to_string(w.pid);struct stat p{},old{},disk{};
    if(stat(base.c_str(),&p)||p.st_uid!=geteuid()||stat((base+"/exe").c_str(),&old)||lstat(bin.c_str(),&disk)||
       !S_ISREG(disk.st_mode)||!S_ISREG(old.st_mode)||old.st_uid!=geteuid()||disk.st_uid!=geteuid()||
       (disk.st_mode&0022)|| (old.st_mode&0022) ||(old.st_dev==disk.st_dev&&old.st_ino==disk.st_ino))return false;
    char b[512];auto len=readlink((base+"/exe").c_str(),b,sizeof b);
    if(len<=0||size_t(len)>=sizeof b||Str(b,size_t(len))!=bin+" (deleted)")return false;
    return read(base+"/cmdline",1024)==bin+Str("\0run\0",5)&&holdsLock(w.pid,lock)&&procStart(w.pid)==w.start;
}
inline bool diskCurrent(const Str &bin){
    struct stat self{},file{};
    return !stat("/proc/self/exe",&self)&&!lstat(bin.c_str(),&file)&&S_ISREG(file.st_mode)&&
           self.st_dev==file.st_dev&&self.st_ino==file.st_ino;
}
inline int handover(const Str &home,const Str &bin,const Str &live){
    if(!diskCurrent(bin))return 2;
    const Str lock=home+"/owner.lock";
    int fd=open(lock.c_str(),O_RDWR|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return errno==ENOENT?0:2;
    if(!flock(fd,LOCK_EX|LOCK_NB)){close(fd);return 0;}
    close(fd);
    auto raw=privateRead(live,32768);auto x=raw?parseLive(*raw):std::optional<Live>{};
    if(!x||!obsolete(x->worker,bin,lock))return 2;
    // Do not signal while an old transaction is outstanding. Never use a
    // numeric PID or SIGKILL as a fallback. No recovery by this helper.
#if defined(__NR_pidfd_open) && defined(__NR_pidfd_send_signal)
    int h=int(syscall(__NR_pidfd_open,x->worker.pid,0));if(h<0)return 2;
    struct stat st{};
    bool safe=obsolete(x->worker,bin,lock)&&diskCurrent(bin)&&
              lstat((home+"/owned").c_str(),&st)<0&&errno==ENOENT;
    if(!safe||syscall(__NR_pidfd_send_signal,h,SIGTERM,nullptr,0)){close(h);return 2;}
    pollfd item{h,POLLIN,0};int r=poll(&item,1,4000);close(h);
    return r>0&&(item.revents&POLLIN)?0:2;
#else
    return 2;
#endif
}
}
