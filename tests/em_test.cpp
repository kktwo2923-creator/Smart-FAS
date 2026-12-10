#include "../native/em/model.hpp"
#include <cassert>
#include <fstream>
#include <cstdio>
#include <string_view>
using namespace sfasem;
static void put(const fs::path &p,std::string_view s){std::ofstream f(p);assert(f);f<<s<<'\n';assert(f);}
static void row(const fs::path &p,unsigned f,unsigned perf,unsigned power){
    auto d=p/("ps:"+std::to_string(f));fs::create_directories(d);
    put(d/"frequency",std::to_string(f));put(d/"performance",std::to_string(perf));put(d/"power",std::to_string(power));
}
int main(){
    char t[]="/tmp/sfas-em-XXXXXX"; assert(mkdtemp(t));const fs::path root(t), a=root/"cpu0", b=root/"cpu6";
    const std::vector<unsigned> c{0,1,2,3};const std::vector<uint32_t> f{400000,800000,1200000};
    auto check=[&](std::string_view what){auto x=inspect(root,c,f);assert(what==x.status);return x;};
    assert(std::string_view(inspect((root/"absent").string(),c,f).status)=="unavailable");
    fs::create_directory(b);put(b/"cpus","6-7");put(b/"flags","0x1");row(b,800000,900,1);
    fs::create_directory(root/"gpu");put(root/"gpu"/"cpus","0-3");put(root/"gpu"/"flags","0x1");
    check("no_matching_domain");
    fs::create_directory(a);put(a/"cpus","0-3");check("unknown_units_or_layout");
    put(a/"flags","0");check("abstract_scale");
    put(a/"flags","0x5");check("artificial");
    put(a/"flags","0x8");check("unknown_units_or_layout");
    put(a/"flags","0x3");check("opp_mismatch");
    row(a,400000,280,200000);row(a,800000,600,300000);row(a,1200000,1024,800000);
    auto ok=check("model_reference");assert(ok.states==3&&ok.best.khz==800000&&ok.best.powerUw==300000);
    auto p=a/"ps:800000";
    put(p/"performance","1025");check("invalid_state");
    put(p/"performance","600");put(p/"power","64000001");check("invalid_state");
    put(p/"power","170000");put(p/"frequency","800001");check("invalid_state");
    put(p/"frequency","800000");ok=check("model_reference");assert(ok.best.khz==800000);
    fs::remove(p/"power");fs::create_symlink(b/"ps:800000"/"power",p/"power");check("invalid_state");
    fs::remove(p/"power");put(p/"power","300000");
    fs::create_directory(root/"cpu1");put(root/"cpu1"/"cpus","0-3");check("ambiguous_domain");
    assert(cpulist("0-1,6,7")==std::vector<unsigned>({0,1,6,7}));
    for(auto s:{"0-65535","6-2","0,0","0,","0-3,2","-1","1-2-3"})assert(cpulist(s).empty());
    fs::remove_all(root);
    puts("PASS EM reference, absent debugfs, abstract/artificial, mismatched CPUs/OPPs, symlink, malformed and nonmonotonic capacity");
}
