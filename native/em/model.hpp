#pragma once
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fcntl.h>
#include <optional>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

// Diagnostic only. Linux debugfs is not a stable ABI. Only the checked
// v6.12 layout is interpreted, and no hint from here orders runtime tuning.
namespace sfasem {
namespace fs = std::filesystem;
struct Row {uint32_t khz=0,performance=0; uint64_t powerUw=0;};
struct Result {const char *status="unavailable"; size_t states=0; Row best{};};

inline std::string text(const fs::path &p) {
    const int fd=open(p.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return {};
    std::string s;
    char b[512];
    for(;;){
        const auto n=read(fd,b,sizeof b);
        if(n<0&&errno==EINTR)continue;
        if(n<0||s.size()+size_t(n)>1024){s.clear();break;}
        if(n==0)break;
        s.append(b,size_t(n));
    }
    close(fd);
    const auto i=s.find_first_not_of(" \t\r\n");
    return i==std::string::npos?std::string{}:s.substr(i,s.find_last_not_of(" \t\r\n")-i+1);
}
inline std::optional<uint64_t> dec(std::string_view v,int base=10) {
    if(v.empty()||v.size()>20)return {};
    uint64_t n=0;
    const auto r=std::from_chars(v.data(),v.data()+v.size(),n,base);
    return r.ec==std::errc{}&&r.ptr==v.data()+v.size()?std::optional<uint64_t>{n}:std::nullopt;
}
inline std::vector<unsigned> cpulist(std::string_view v) {
    std::vector<unsigned> out;
    for(;;){
        auto comma=v.find(',');auto part=v.substr(0,comma);auto dash=part.find('-');
        auto a=dec(part.substr(0,dash)), b=dash==part.npos?a:dec(part.substr(dash+1));
        if(!a||!b||*b<*a||*b>65535||*b-*a+1>128-out.size()||(!out.empty()&&out.back()>=*a))return {};
        for(auto n=*a;n<=*b;++n)out.push_back(unsigned(n));
        if(comma==v.npos)break;
        v.remove_prefix(comma+1);
    }
    return out;
}
inline std::optional<uint64_t> flags(const fs::path &p) {
    const std::string s=text(p);
    if(s=="0")return 0;
    // v6.12 em_debug_flags_show uses %#lx.
    if(s.rfind("0x",0)!=0)return {};
    return dec(std::string_view(s).substr(2),16);
}
inline Result inspect(const std::string &root,const std::vector<unsigned> &cpus,const std::vector<uint32_t> &opps) {
    if(cpus.empty()||cpus.size()>128||!std::is_sorted(cpus.begin(),cpus.end())||cpus.back()>65535||
       std::adjacent_find(cpus.begin(),cpus.end())!=cpus.end()||opps.empty()||opps.size()>256||!opps.front()||
       !std::is_sorted(opps.begin(),opps.end())||std::adjacent_find(opps.begin(),opps.end())!=opps.end())return {"no_policy_table"};
    std::error_code ec;
    fs::path domain;
    size_t scanned=0;
    for(fs::directory_iterator i(root,ec),end;!ec&&i!=end;i.increment(ec)){
        if(++scanned>512)return {"unsupported_layout"};
        const auto p=i->path(); const auto name=p.filename().string();
        if(name.rfind("cpu",0)!=0)continue;
        const auto id=dec(std::string_view(name).substr(3));
        if(!id||!std::binary_search(cpus.begin(),cpus.end(),*id))continue;
        if(!fs::is_directory(i->symlink_status(ec))||ec)continue;
        if(cpulist(text(p/"cpus"))!=cpus)continue;
        if(!domain.empty())return {"ambiguous_domain"};
        domain=p;
    }
    if(ec)return {};
    if(domain.empty())return {"no_matching_domain"};
    const auto mask=flags(domain/"flags");
    if(!mask||(*mask&~7ULL))return {"unknown_units_or_layout"};
    if(*mask&4)return {"artificial"};
    if(!(*mask&1))return {"abstract_scale"};
    std::vector<Row> rows;
    scanned=0;
    for(fs::directory_iterator i(domain,ec),end;!ec&&i!=end;i.increment(ec)){
        if(++scanned>512)return {"unsupported_layout"};
        const auto p=i->path(); const auto name=p.filename().string();
        if(name.rfind("ps:",0)!=0)continue;
        if(!fs::is_directory(i->symlink_status(ec))||ec)return {"unsupported_layout"};
        const auto id=dec(std::string_view(name).substr(3));
        const auto f=dec(text(p/"frequency")), perf=dec(text(p/"performance")), uw=dec(text(p/"power"));
        if(!id||!f||*id!=*f||!*f||*f>UINT32_MAX||!perf||!*perf||*perf>65536||!uw||!*uw||*uw>64000000)
            return {"invalid_state"};
        if(rows.size()>=opps.size())return {"opp_mismatch"};
        rows.push_back({uint32_t(*f),uint32_t(*perf),*uw});
    }
    if(ec)return {"unsupported_layout"};
    std::sort(rows.begin(),rows.end(),[](auto &a,auto &b){return a.khz<b.khz;});
    if(rows.size()!=opps.size())return {"opp_mismatch"};
    Row best{};
    for(size_t j=0;j<rows.size();++j){
        const auto &x=rows[j];
        if(x.khz!=opps[j])return {"opp_mismatch"};
        if(j&&rows[j-1].performance>x.performance)return {"invalid_state"};
        if(!best.khz||uint64_t(x.performance)*best.powerUw>uint64_t(best.performance)*x.powerUw)best=x;
    }
    if(flags(domain/"flags")!=mask||cpulist(text(domain/"cpus"))!=cpus)return {"changed"};
    return {"model_reference",rows.size(),best};
}
} // namespace sfasem
