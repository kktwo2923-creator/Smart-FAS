#pragma once
#include "runtime_log.hpp"
namespace sf {
constexpr const char *moduleBin="/data/adb/modules/ktwo_smartfas/bin/smartfas";
constexpr const char *toastDex="/data/adb/modules/ktwo_smartfas/bin/fas-toast.dex";
constexpr const char *toastClass="smartfas.notify.RootToast";
constexpr int64_t cueLimitNs=6000000000LL;

// A single in-process attempt per foreground entry; a global cooldown keeps
// repeated activity switches or recoveries from spraying SystemUI.
struct CueBudget {
    Str shownFor;
    unsigned epoch=0, attemptedEpoch=0;
    int64_t lastAttempt=0;
    Str entered;
    void foreground(const Str &p){if(p!=entered){entered=p;++epoch;}}
    bool take(const Str &p,int64_t now){
        if(p.empty()||p!=entered||(shownFor==p&&attemptedEpoch==epoch)||
           (lastAttempt&&now-lastAttempt<12000000000LL))return false;
        shownFor=p;attemptedEpoch=epoch;lastAttempt=now;return true;
    }
};
inline unsigned knownPackageUid(const char *package) {
    return [package]()->unsigned {
        int f[2];if(pipe2(f,O_CLOEXEC|O_NONBLOCK))return 0;
        pid_t pid=fork();
        if(pid==0){close(f[0]);if(dup2(f[1],1)<0)_exit(127);close(f[1]);
            execl("/system/bin/cmd","cmd","package","list","packages","--user","0","-U",package,(char*)nullptr);_exit(127);}
        close(f[1]);if(pid<0){close(f[0]);return 0;}
        Str text;bool eos=false;int st=-1;const auto deadline=bootNs()+400000000;
        for(int i=0;i<42&&bootNs()<deadline&&!eos;++i){
            pollfd p{f[0],POLLIN,0};if(poll(&p,1,10)<=0)continue;
            char b[1024];const auto n=::read(f[0],b,sizeof(b));if(!n){eos=true;break;}
            if(n<0)continue;
            if(text.size()+size_t(n)>16384)break;
            text.append(b,size_t(n));
        }
        close(f[0]);
        pid_t q=0;
        for(unsigned i=0;i<20&&bootNs()<deadline;++i){
            q=waitpid(pid,&st,WNOHANG);
            if(q==pid||(q<0&&errno!=EINTR))break;
            (void)poll(nullptr,0,5);
        }
        if(q!=pid){if(q==0||(q<0&&errno==EINTR)){kill(pid,SIGKILL);while(waitpid(pid,&st,0)<0&&errno==EINTR){}}return 0;}
        if(!eos||!WIFEXITED(st)||WEXITSTATUS(st))return 0;
        Lines rows(text);Str row;const Str prefix=Str("package:")+package+" uid:";unsigned found=0;
        while(std::getline(rows,row))if(row.rfind(prefix,0)==0){
            const auto n=integer(row.substr(prefix.size()));
            if(!n||*n<1000||*n>19999||found)return 0;
            found=unsigned(*n);
        }
        return found;
    }();
}
inline unsigned systemUiUid(){return knownPackageUid("com.android.systemui");}
inline bool protectedDex(const Str &p) {
    struct stat st{};
    return lstat(p.c_str(),&st)==0&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&!(st.st_mode&0222)&&st.st_size>100;
}
// Fixed program paths/arguments. Lease lifetime is inherited through stdin as
// an empty pipe; EOF asks the Java helper to cancel only its own Toast token.
struct CueJob {
    pid_t pid=-1;
    int lease=-1,rd=-1,code=-1;
    Str text;
    bool done=false,overflow=false;
    CueJob()=default;
    CueJob(const CueJob&)=delete;
    CueJob& operator=(const CueJob&)=delete;
    ~CueJob(){cancel();}
    bool launch(bool check=false,const Str &dex=toastDex){
        if(pid>0||!protectedDex(dex))return false;
        int a[2],b[2];
        if(pipe2(a,O_CLOEXEC))return false;
        if(pipe2(b,O_CLOEXEC|O_NONBLOCK)){close(a[0]);close(a[1]);return false;}
        pid=fork();
        if(!pid){
            if(dup2(a[0],0)<0||dup2(b[1],1)<0)_exit(126);
            const int z=open("/dev/null",O_WRONLY|O_CLOEXEC);
            if(z>=0){dup2(z,2);close(z);}
            close(a[0]);close(a[1]);close(b[0]);close(b[1]);
            // ART needs normal Android boot class path/runtime variables.
            if(setenv("CLASSPATH",dex.c_str(),1))_exit(126);
            execl("/system/bin/app_process64","app_process64","/system/bin",toastClass,
                  check?"check":"post",(char*)nullptr);
            _exit(127);
        }
        close(a[0]);close(b[1]);
        if(pid<0){close(a[1]);close(b[0]);return false;}
        lease=a[1];rd=b[0];return true;
    }
    void pump(){
        if(rd<0)return;
        char buf[256];
        for(;;){const auto n=::read(rd,buf,sizeof(buf));if(n<0&&errno==EINTR)continue;
            if(n<=0)break;
            if(text.size()+size_t(n)>4096){overflow=true;break;}
            text.append(buf,size_t(n));}
    }
    bool pollExit(){
        if(done||pid<=0)return true;
        pump();int st=0;const auto v=waitpid(pid,&st,WNOHANG);
        if(v==0||(v<0&&errno==EINTR))return false;
        if(v==pid&&WIFEXITED(st))code=WEXITSTATUS(st);
        done=true;pid=-1;pump();return true;
    }
    bool has(const Str &line) const {return !overflow&&("\n"+text).find("\n"+line+'\n')!=Str::npos;}
    bool shown() const {return has("ACK shown_callback");}
    bool completed() const {return code==0&&shown()&&has("OK hidden_callback");}
    Str detail() const {
        if(overflow)return "cue_protocol_error";
        Lines lines(text);Str l;
        while(std::getline(lines,l))if(l.rfind("ERR ",0)==0)return plain(l.substr(4),80);
        return completed()?"shown_callback":"cue_no_confirmation";
    }
    void cancel() noexcept {
        if(lease>=0){close(lease);lease=-1;}
        if(pid>0){
            int st=0;
            for(int i=0;i<20&&pid>0;i++){
                const auto r=waitpid(pid,&st,WNOHANG);
                if(r==pid||(r<0&&errno!=EINTR))pid=-1;
                if(pid>0)usleep(10000);
            }
            if(pid>0){kill(pid,SIGKILL);while(waitpid(pid,&st,0)<0&&errno==EINTR){}pid=-1;}
        }
        if(rd>=0){close(rd);rd=-1;}
    }
};
} // sf
