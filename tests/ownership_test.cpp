// Only in-memory policies and private temporary files. No host CPU paths.
#include "../native/app/live.hpp"
#include <cassert>
#include <filesystem>
using namespace sf;
namespace fs = std::filesystem;
static const Str boot="01234567-89ab-cdef-0123-456789abcdef";
static const Str later="11234567-89ab-cdef-0123-456789abcdef";
static constexpr Pair base{100,900};
struct Mock : NodeIo {
    Pair actual=base;
    int writes=0,failAt=0;
    bool get(unsigned,Pair &value) override {value=actual;return true;}
    bool put(unsigned,bool floor,int64_t k) override {
        if (++writes==failAt)return false;
        (floor?actual.lo:actual.hi)=k;
        return true;
    }
};
static void failedRequest(const Str &path) {
    Mock io;
    Ledger a(io,path,boot);
    a.v.push_back({0,base,base});
    io.failAt=2;
    assert(!a.apply({{200,800}}) && a.error=="policy_write_failed");
    io.actual.hi=800; // The failed request did not do this.
    Ledger restart(io,path,boot);
    assert(restart.recover());
    assert(io.actual.lo==100 && io.actual.hi==800 && io.writes==3);
}
int main(){
    char d[]="/tmp/sfas-ownership-XXXXXX";
    assert(mkdtemp(d));
    failedRequest(Str(d)+"/owned");
    fs::remove_all(d);
}
