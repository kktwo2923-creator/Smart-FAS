#include "../native/app/handover.hpp"
#include <filesystem>
#include <cassert>
#include <sys/wait.h>
#include <cstdio>
using namespace sf;
namespace fs=std::filesystem;
int main(int argc,char **argv){
    if(argc==2&&Str(argv[1])=="handover"){
        const Str path=argv[0];const Str root=fs::path(path).parent_path().string();
        if(root.rfind("/tmp/sfas-worker-",0)!=0||path!=root+"/worker")return 5;
        return handover(root,path,root+"/state");
    }
    if(argc==2&&Str(argv[1])=="run"){ 
        alarm(15);const Str dir=fs::path(argv[0]).parent_path().string();
        int lk=open((dir+"/owner.lock").c_str(),O_RDWR|O_CREAT,0600);assert(lk>=0&&!flock(lk,LOCK_EX));
        assert(atomic(dir+"/ready","1"));for(;;)pause();
    }
    umask(0077);char tmp[]="/tmp/sfas-worker-XXXXXX";assert(mkdtemp(tmp));const Str home=tmp,bin=home+"/worker",lock=home+"/owner.lock";
    fs::copy_file("/proc/self/exe",bin);assert(!chmod(bin.c_str(),0700));
    pid_t p=fork();assert(p>=0);if(!p){execl(bin.c_str(),bin.c_str(),"run",(char*)nullptr);_exit(127);}
    for(int i=0;i<300&&access((home+"/ready").c_str(),F_OK);i++)usleep(10000);
    Worker w{"123-4",p,procStart(p).value()};
    assert(workerMatches(w,bin)&&holdsLock(p,lock)&&!obsolete(w,bin,lock));
    assert(!unlink(bin.c_str()));fs::copy_file("/proc/self/exe",bin);assert(!chmod(bin.c_str(),0700));
    assert(!workerMatches(w,bin)&&obsolete(w,bin,lock));
    Worker other=w;other.start++;assert(!obsolete(other,bin,lock));
    assert(!obsolete(w,bin,home+"/invalid"));
    assert(handover(home,bin,home+"/missing")!=0); // calling image differs
    // Exercise the real handover path in a separate copy, including vetoes.
    auto runNew=[&](){
        const auto q=fork();assert(q>=0);
        if(!q){execl(bin.c_str(),bin.c_str(),"handover",(char*)nullptr);_exit(127);}
        int st=0;assert(waitpid(q,&st,0)==q&&WIFEXITED(st));return WEXITSTATUS(st);
    };
    Live live{other,bootNs(),0,0,"{}",0};
    assert(atomic(home+"/state",wrapper(live))&&runNew()==2&&obsolete(w,bin,lock));
    live.worker=w;assert(atomic(home+"/state",wrapper(live)));
    assert(atomic(home+"/owned","unverified")&&runNew()==2&&obsolete(w,bin,lock));
    assert(!unlink((home+"/owned").c_str()));
    assert(runNew()==0);int st;assert(waitpid(p,&st,0)==p&&WIFSIGNALED(st)&&WTERMSIG(st)==SIGTERM);
    assert(!obsolete(w,bin,lock));fs::remove_all(home);
    puts("PASS private child: current, superseded, wrong generation, wrong lock and stale worker");
}
