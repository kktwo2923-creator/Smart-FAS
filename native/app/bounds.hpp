#pragma once
#include "common.hpp"
#include "runtime_log.hpp"
#include <memory>
namespace sf {
struct Pair {
    int64_t lo = 0, hi = 0;
    bool operator==(const Pair&o)const { return lo == o.lo && hi == o.hi; }
    bool operator!=(const Pair&o)const { return !(*this == o); }
    int64_t &at(bool floor) {return floor ? lo : hi;}
    int64_t at(bool floor)const {return floor ? lo : hi;}
};
struct NodeId {
    uint64_t dev=0, ino=0;
    bool operator==(const NodeId &o)const {return dev==o.dev && ino==o.ino;}
};
using Nodes=std::array<NodeId,2>; // min, max
struct Bound {
    unsigned id=0;
    Pair base{}, last{};
    Nodes nodes{};
};
struct NodeIo {
    virtual ~NodeIo() = default;
    virtual bool get(unsigned, Pair &) = 0;
    virtual bool put(unsigned, bool, int64_t) = 0;
    // The two-method P9 in-memory adapter has no kernel identities. Its
    // journal is never accepted by SysIo (or vice versa).
    virtual bool physical()const {return false;}
    virtual bool inspect(unsigned id, Pair &p, Nodes &n) {
        n={};return get(id,p);
    }
    virtual bool guarded(const Bound &b, Pair before, bool floor, int64_t k, Str &why) {
        Nodes n;Pair cur;
        if(!inspect(b.id,cur,n)||n!=b.nodes)why="node_identity_changed";
        else if(cur!=before)why="external_policy_change";
        else if(!put(b.id,floor,k))why="policy_write_failed";
        else return true;
        return false;
    }
};
struct SysIo: NodeIo {
    Str root;
    explicit SysIo(Str r="/sys/devices/system/cpu/cpufreq"):root(std::move(r)) {}
    Str path(unsigned id,bool floor)const {
        return root+"/policy"+std::to_string(id)+"/"+leaf(floor);
    }
    bool physical()const override {return true;}
    bool get(unsigned id,Pair &p)override {
        Nodes n;return inspect(id,p,n);
    }
    bool put(unsigned id,bool floor,int64_t k)override {
        Bound b{id};Str why;
        return inspect(id,b.last,b.nodes)&&guarded(b,b.last,floor,k,why);
    }
    bool inspect(unsigned id,Pair &p,Nodes &n)override {
        OpenPair files;
        return sample(id,files,p,n,-1);
    }
    bool guarded(const Bound &b,Pair before,bool floor,int64_t k,Str &why)override {
        const int target=floor?0:1;
        OpenPair files;
        Pair now;Nodes n;
        const Str text=std::to_string(k)+"\n";
        if(!sample(b.id,files,now,n,target)||n!=b.nodes){why="node_identity_changed";return false;}
        if(now!=before){why="external_policy_change";return false;}
        if(k<=0||k>10000000||(floor?k>now.hi:k<now.lo)){why="outside_snapshot";return false;}
        // pread left this very descriptor at offset 0. sysfs expects a
        // complete command in ONE store, not a loop over short writes.
        auto &file=files.fd[target];
        const auto written=::write(file,text.data(),text.size());
        const int rc=close(file);file=-1;
        if(written!=ssize_t(text.size())||rc){why="policy_write_failed";return false;}
        return true;
    }
private:
    struct OpenPair {
        int fd[2]={-1,-1};
        ~OpenPair(){for(int i:fd)if(i>=0)close(i);}
    };
    static const char *leaf(bool floor){return floor?"scaling_min_freq":"scaling_max_freq";}
    int directory(unsigned id)const {
        constexpr int flags=O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW;
        const int r=open(root.c_str(),flags);
        if(r<0)return -1;
        const int dir=openat(r,("policy"+std::to_string(id)).c_str(),flags);
        close(r);return dir;
    }
    static bool identity(const struct stat &s,NodeId &out){
        if(!S_ISREG(s.st_mode)||s.st_nlink!=1||!s.st_ino)return false;
        out={uint64_t(s.st_dev),uint64_t(s.st_ino)};return true;
    }
    static bool numberAt(int fd,int64_t &value){
        char buf[64];const auto n=pread(fd,buf,sizeof buf,0);
        if(n<=0||size_t(n)>=sizeof buf)return false;
        const auto s=trim(Str(buf,size_t(n)));
        if(!digits(s))return false;
        const auto x=integer(s);
        if(!x||*x<=0||*x>10000000)return false;
        value=*x;return true;
    }
    bool sample(unsigned id,OpenPair &files,Pair &out,Nodes &ids,int target)const {
        int dir=directory(id);
        if(dir<0)return false;
        for(int i=0;i<2;++i)files.fd[i]=openat(dir,leaf(!i),O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK|(target==i?O_RDWR:O_RDONLY));
        close(dir);
        struct stat st{};
        for(int i=0;i<2;++i)if(fstat(files.fd[i],&st)||!identity(st,ids[i]))return false;
        if(ids[0]==ids[1]||!numberAt(files.fd[0],out.lo)||!numberAt(files.fd[1],out.hi)||out.lo>out.hi)return false;
        // Re-resolve BOTH names after reading, including the policy directory.
        dir=directory(id);
        if(dir<0)return false;
        bool ok=true;
        for(int i=0;i<2;++i){
            NodeId named;
            if(fstatat(dir,leaf(!i),&st,AT_SYMLINK_NOFOLLOW)||!identity(st,named)||!(named==ids[i]))ok=false;
        }
        close(dir);return ok;
    }
};
// One owner under owner.lock. Every operation is a separate transaction:
//   P = pre-write image + intent, never authority for the requested value.
//   C = confirmed image, published only after a successful store AND readback.
// A crash in between cannot be distinguished from another writer. Block on
// ambiguous requests rather than silently promote them to confirmed writes.
struct Ledger {
    NodeIo &io;
    Str path,boot;
    std::vector<Bound> v;
    int in=-1;
    bool f=false;
    int64_t wanted=0;
    Str error;
    Ledger(NodeIo &i,Str p,Str b):io(i),path(std::move(p)),boot(std::move(b)){}
    bool pin(){
        error.clear();
        if(in!=-1||v.empty()||v.size()>16)return fail("invalid_snapshot");
        auto copy=v;
        for(auto &b:copy){
            Pair now;Nodes ids;
            if(!io.inspect(b.id,now,ids)||(b.nodes!=Nodes{}&&ids!=b.nodes))return fail("node_identity_changed");
            if(now!=b.last)return fail("external_policy_change");
            if(b.nodes==Nodes{}&&io.physical()&&b.last!=b.base)return fail("invalid_snapshot");
            b.nodes=ids;
        }
        if(!sane(copy,io.physical()))return fail("invalid_snapshot");
        v.swap(copy);
        return true;
    }
    bool save(){
        if(!uuid(boot))return fail("boot_id_unavailable");
        if(!sane(v,io.physical())||!intentOK())return fail("journal_invalid");
        if(!atomic(path,encode()))return fail("journal_io");
        return true;
    }
    bool validNow(){
        if(in!=-1)return fail("journal_unconfirmed");
        for(const auto &b:v)if(!matches(b,b.last,false))return false;
        return !v.empty();
    }
    bool apply(const std::vector<Pair> &to){
        error.clear();
        if(to.size()!=v.size()||!sane(v,io.physical()))return fail("invalid_snapshot");
        if(!validNow())return false;
        for(size_t i=0;i<v.size();++i){
            const auto p=to[i];const auto &b=v[i];
            if(p.lo<b.base.lo||p.hi>b.base.hi||p.lo>p.hi)return fail("outside_snapshot");
        }
        for(size_t i=0;i<v.size();++i){
            auto &b=v[i];const auto p=to[i];
            const bool lowFirst=p.lo<=b.last.hi;
            for(bool floor:{lowFirst,!lowFirst}){
                const int64_t k=p.at(floor);
                if(k==b.last.at(floor))continue;
                if(!validNow())return false;
                in=int(i);f=floor;wanted=k;
                if(!save())return false;
                // Recheck under the opened write handle AFTER durable intent.
                if(!io.guarded(b,b.last,floor,k,error)){
                    // Failed requests acquire no rights. Keep the previous
                    // confirmed values for recovery of any earlier changes.
                    in=-1;
                    if(!save())return false;
                    return false;
                }
                Pair expect=b.last;expect.at(floor)=k;
                if(!matches(b,expect,true))return false;
                b.last=expect;in=-1;
                if(!save())return false;
            }
        }
        return validNow();
    }
    enum Load {NONE,LOADED,OLD,BAD};
    Load load(){
        v.clear();in=-1;f=false;wanted=0;error.clear();
        struct stat st{};
        if(lstat(path.c_str(),&st))return errno==ENOENT?NONE:BAD;
        if(!S_ISREG(st.st_mode)||st.st_nlink!=1)return BAD;
        const auto text=privateRead(path,8192);
        if(!text||!uuid(boot))return BAD;
        Lines stream(*text);Str line,h,id,extra;
        if(!std::getline(stream,line))return BAD;
        Lines head(line);
        if(!(head>>h>>id)||!uuid(id))return BAD;
        if(h=="SF1"&&!(head>>extra)){
            // P9 never captured kernel identities, even for committed rows.
            if(id!=boot)return OLD;
            error="legacy_journal_unverified";return BAD;
        }
        int physical=-1,count=0;
        if(h!="SF2"||!(head>>physical>>count)||count<1||count>16||physical!=int(io.physical()))return BAD;
        Ledger parsed(io,path,id);
        for(int i=0;i<count;++i){
            if(!std::getline(stream,line))return BAD;
            Lines row(line);Bound b;
            if(!(row>>b.id>>b.base.lo>>b.base.hi>>b.last.lo>>b.last.hi))return BAD;
            for(auto &n:b.nodes)if(!(row>>n.dev>>n.ino))return BAD;
            parsed.v.push_back(b);
        }
        if(!std::getline(stream,line))return BAD;
        if(line!="C"){
            Lines row(line);Str tag;
            if(!(row>>tag>>parsed.in>>parsed.f>>parsed.wanted)||tag!="P"||parsed.in<0)return BAD;
        }
        // Exact canonical form also rejects missing/truncated records,
        // extra fields, signed unsigned numbers and trailing data.
        if(!sane(parsed.v,physical)||!parsed.intentOK()||*text!=parsed.encode())return BAD;
        if(id!=boot)return OLD;
        in=parsed.in;f=parsed.f;wanted=parsed.wanted;v.swap(parsed.v);
        return LOADED;
    }
    bool recover(){
        const auto l=load();
        if(l==NONE)return true;
        if(l==BAD)return fail(error.empty()?"journal_invalid":error);
        if(l==OLD)return discard();
        bool ok=true;
        for(size_t i=0;i<v.size();++i){
            auto &b=v[i];
            for(bool floor:{true,false}){
                const auto old=b.base.at(floor),last=b.last.at(floor);
                const bool pending=in==int(i)&&f==floor;
                if(last==old&&!pending)continue;
                Pair cur;Nodes nodes;
                if(!io.inspect(b.id,cur,nodes)){
                    error="node_identity_changed";ok=false;continue;
                }
                const auto now=cur.at(floor);
                if(pending&&now==wanted&&now!=old){
                    error="journal_unconfirmed";ok=false;continue;
                }
                // Yield a changed bound, even when its sibling is still ours.
                // A matching value alone NEVER licenses writing a new inode.
                if(now==last&&now!=old){
                    if(nodes!=b.nodes){error="node_identity_changed";ok=false;continue;}
                    if((floor?old>cur.hi:old<cur.lo)){
                        error="restore_unconfirmed";ok=false;continue;
                    }
                    Pair expect=cur;expect.at(floor)=old;
                    if(!io.guarded(b,cur,floor,old,error)||!matches(b,expect,true)){
                        ok=false;continue;
                    }
                }
                // Persist retirement as well: retries after partial recovery
                // may not reclaim a bound previously yielded or released.
                if(pending)in=-1;
                b.last.at(floor)=old;
                if(!save())return false;
            }
        }
        return ok&&discard();
    }
private:
    bool fail(Str why){error=std::move(why);return false;}
    bool discard(){
        if(unlink(path.c_str())&&errno!=ENOENT)return fail("journal_io");
        return true;
    }
    bool matches(const Bound &b,Pair expect,bool readback){
        Pair now;Nodes n;
        if(!io.inspect(b.id,now,n))return fail(io.physical()?"node_identity_changed":"policy_read_failed");
        if(now!=expect)return fail(readback?"policy_readback_mismatch":"external_policy_change");
        if(n!=b.nodes)return fail("node_identity_changed");
        return true;
    }
    static bool uuid(const Str &id){
        if(!bootid(id))return false;
        for(size_t i=0;i<id.size();++i)
            if((id[i]=='-')!=(i==8||i==13||i==18||i==23))return false;
        return true;
    }
    static bool sane(const std::vector<Bound> &rows,bool physical){
        if(rows.empty()||rows.size()>16)return false;
        std::vector<NodeId> seen;
        for(const auto &b:rows){
            if(b.id>=4096||b.base.lo<=0||b.base.hi>10000000||b.last.lo<b.base.lo||
               b.last.hi>b.base.hi||b.last.lo>b.last.hi)return false;
            for(const auto &a:rows)if(&a!=&b&&a.id==b.id)return false;
            if(!physical){if(b.nodes!=Nodes{})return false;continue;}
            for(auto n:b.nodes){
                if(!n.ino||std::find(seen.begin(),seen.end(),n)!=seen.end())return false;
                seen.push_back(n);
            }
        }
        return true;
    }
    bool intentOK()const {
        if(in==-1)return true;
        if(in<0||size_t(in)>=v.size())return false;
        const auto &b=v[in];
        return wanted>=b.base.lo&&wanted<=b.base.hi&&wanted!=b.last.at(f)&&
               (f?wanted<=b.last.hi:wanted>=b.last.lo);
    }
    Str encode()const {
        std::ostringstream s;
        s<<"SF2 "<<boot<<' '<<io.physical()<<' '<<v.size()<<'\n';
        for(const auto &b:v){
            s<<b.id<<' '<<b.base.lo<<' '<<b.base.hi<<' '<<b.last.lo<<' '<<b.last.hi;
            for(auto n:b.nodes)s<<' '<<n.dev<<' '<<n.ino;
            s<<'\n';
        }
        if(in<0)s<<"C\n";
        else s<<"P "<<in<<' '<<f<<' '<<wanted<<'\n';
        return s.str();
    }
};
} // sf
