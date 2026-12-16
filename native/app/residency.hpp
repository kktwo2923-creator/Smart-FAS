#pragma once
#include "adaptive.hpp"
#include "live.hpp"
#include <dirent.h>
#include <charconv>

namespace sf::adapt {
using Counts=std::vector<uint64_t>;
// A CPU header may denote a policy representative. Do not infer it from order.
inline bool readTicks(const Str& s,const std::vector<Domain>& v,Counts& out){
    if(s.empty()||v.empty()||v.size()>SFAS_MAX_POLICIES)return false;
    Counts ticks(v.size());std::vector<bool> seen(v.size(),false);
    const char *p=s.data(),*end=p+s.size(); int axis=-1;unsigned rows=0;
    auto number=[&](uint64_t &x){
        auto r=std::from_chars(p,end,x);p=r.ptr;return r.ec==std::errc();
    };
    while(p<end){
        uint64_t x=0,y=0;
        if(end-p>3 && !std::memcmp(p,"cpu",3)){
            if(axis>=0&&!rows)return false;
            p+=3; if(!number(x)||x>4095)return false;
            axis=-1;rows=0;
            for(size_t i=0;i<v.size();++i){
                const auto &members=v[i].cpu;
                if(std::find(members.begin(),members.end(),x)==members.end())continue;
                if(axis!=-1||seen[i])return false;
                axis=int(i);seen[i]=true;
            }
            if(axis<0)return false;
        }else{
            if(axis<0||!number(x)||!x||x>10000000||p==end||*p!=' ')return false;
            while(p<end&&*p==' ')++p;
            if(!number(y)||y>UINT64_MAX-ticks[axis]||++rows>512)return false;
            ticks[axis]+=y;
        }
        if(p!=end&&*p++!='\n')return false;
    }
    if(!rows || std::find(seen.begin(),seen.end(),false)!=seen.end())return false;
    out=std::move(ticks);return true;
}
struct Task {uint64_t birth;Counts ticks;};
using Tasks=std::map<uint32_t,Task>;
struct Residency {
    Tasks prior;
    int64_t at=0;
    Counts feed(Tasks next,size_t n,int64_t now,long hz){
        Counts delta(n);
        if(at>0 && now>at && now-at<=1600*ms && hz>=10 && hz<=10000){
            const uint64_t cap=uint64_t(double(now-at)*hz*1e-9)+5;
            for(const auto &[tid,t]:next){
                auto pos=prior.find(tid);
                if(pos==prior.end()||!t.birth||pos->second.birth!=t.birth)continue;
                const auto &a=pos->second.ticks,&b=t.ticks;
                if(a.size()!=n||b.size()!=n)continue;
                uint64_t sum=0;bool valid=true;
                for(size_t j=0;j<n;j++){
                    if(b[j]<a[j]||b[j]-a[j]>cap-sum){valid=false;break;}
                    sum+=b[j]-a[j];
                }
                if(valid)for(size_t j=0;j<n;j++)delta[j]+=b[j]-a[j];
            }
        }
        prior=std::move(next);at=now;return delta;
    }
    static Str sampleFile(int directory,const Str &name,size_t limit){
        // procfs files have nominal size zero. Avoid a separate iostream and
        // large locale buffer for every short stat and residency record.
        int fd=openat(directory,name.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
        if(fd<0)return {};
        char buf[4096];Str result;
        while(true){
            const auto n=::read(fd,buf,sizeof buf);
            if(n<0&&errno==EINTR)continue;
            if(!n)break;
            if(n<0||result.size()+size_t(n)>limit){result.clear();break;}
            result.append(buf,size_t(n));
        }
        close(fd);return result;
    }
    static bool scan(uint32_t pid,uint64_t birth,const std::vector<Domain>& v,Tasks &out){
        if(pid<2 || pid>INT32_MAX || !birth || procStart(pid)!=birth)return false;
        const auto begin=mono();const auto path="/proc/"+std::to_string(pid)+"/task";
        DIR *dir=opendir(path.c_str());if(!dir)return false;
        Tasks tmp; bool ok=true;unsigned seen=0,missed=0;
        while(true){
            errno=0;auto row=readdir(dir);if(!row){if(errno)ok=false;break;}
            const Str tid=row->d_name;if(tid=="."||tid=="..")continue;
            auto t=integer(tid);
            if(!t||*t<=1||*t>INT32_MAX||!digits(tid)||++seen>512||mono()-begin>24*ms){ok=false;break;}
            const auto root=tid+"/";
            const auto stat=sampleFile(dirfd(dir),root+"stat",4096);
            const auto close=stat.rfind(") ");
            if(close==Str::npos){++missed;continue;}
            const char *s=stat.c_str()+close+2;
            for(int k=3;k<22&&s;k++){s=std::strchr(s,' ');if(s)++s;}
            uint64_t ticks=0;
            if(!s){++missed;continue;}
            const auto r=std::from_chars(s,stat.c_str()+stat.size(),ticks);
            if(r.ec!=std::errc()||*r.ptr!=' '||!ticks){++missed;continue;}
            Counts totals;
            if(!readTicks(sampleFile(dirfd(dir),root+"time_in_state",32768),v,totals)){++missed;continue;}
            tmp.emplace(uint32_t(*t),Task{ticks,std::move(totals)});
        }
        closedir(dir);
        if(!ok||mono()-begin>24*ms||missed*10>seen||!tmp.count(pid)||tmp.at(pid).birth!=birth||procStart(pid)!=birth)return false;
        out=std::move(tmp);return true;
    }
};
}
