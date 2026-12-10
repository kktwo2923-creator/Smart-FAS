#include "../native/app/bounds.hpp"
#include "../native/app/power.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace sf;
struct Fake: NodeIo {
    std::map<unsigned, Pair> nodes{{0, {1, 5}}, {6, {2, 8}}};
    int writes = 0, failAt = -1;
    bool get(unsigned i, Pair&v)override {
        if (!nodes.count(i))return false;
        v = nodes[i];
        return true;
    } bool put(unsigned i, bool f, int64_t k)override {
        if (++writes == failAt)return false;
        auto&v = nodes.at(i);
        if ((f && k > v.hi) || (!f && k < v.lo))return false;
        (f ? v.lo : v.hi) = k;
        return true;
    }
};
void ledger(const Str&path) {
    Fake io;
    Str uuid = "eabc0000-fabc-1234-beef-123456789012";
    auto base = io.nodes;
    Ledger j(io, path, uuid);
    auto setup = [&]() {
        io.nodes = base;
        j.v.clear();
        j.in = -1;
        io.failAt = -1;
        io.writes = 0;
        for (auto&[id, p] : base)j.v.push_back({id, p, p});
    };
    setup();
    assert(j.apply({{3, 4}, {4, 6}}));
    assert(io.writes == 4);
    assert(j.validNow());
    assert(j.recover() && io.nodes == base);
    setup();
    io.failAt = 3;
    assert(!j.apply({{3, 4}, {4, 6}}));
    Ledger restart(io, path, uuid);
    assert(restart.recover() && io.nodes == base);
    setup();
    assert(j.apply({{2, 4}, {3, 6}}));
    io.nodes[6].hi = 5;
    int before = io.writes;
    assert(!j.apply({{3, 5}, {3, 7}}) && io.writes == before);
    assert(j.recover() && io.nodes[6].hi == 5 && io.nodes[6].lo == 2 && io.nodes[0] == base[0]);
    setup();
    assert(j.apply({{4, 4}, {2, 3}}));
    assert(j.apply({{1, 2}, {7, 8}}));
    assert(j.recover() && io.nodes == base);
    setup();
    assert(j.apply({{2, 4}, {4, 7}}));
    Ledger nextBoot(io, path, "fabc0000-fabc-1234-beef-123456789012");
    before = io.writes;
    assert(nextBoot.recover() && io.writes == before);
    setup();
    assert(!j.apply({{1, 6}, {2, 8}}) && !io.writes);
    assert(atomic(path, "corrupt"));
    assert(!j.recover() && !io.writes);
    unlink(path.c_str());
    puts("PASS journals: restore + partial failure + conflict + crossing bounds + new boot + bad record");
}
void config() {
    Config c;
    assert(parseConfig("v 1\nmode off\nreplay 0\n", c) && c.games.empty());
    const Str a = "v 1\nmode control\nreplay 1\ngame com.abc.x 90 72\n";
    assert(parseConfig(a, c) && parseConfig(encode(c), c));
    assert(!parseConfig(a + "game com.abc.x 120 90", c));
    assert(!parseConfig("v 1\nmode observe\nreplay 0\n", c));
    assert(!parseConfig(a + "zz 1", c));
    assert(!parseConfig(a+"game com.zz 40 50",c));
    assert(c.games.at("com.abc.x").objective=="power"&&encode(c)==a);
    const Str e="efficiency",p="power",bad="efficiency;id";
    assert(updateProfile(c.games,"com.abc.x","90","72",&e));
    assert(encode(c).rfind("v 2\n",0)==0&&parseConfig(encode(c),c));
    assert(updateProfile(c.games,"com.abc.x","91","72",nullptr)&&c.games.at("com.abc.x").objective==e);
    assert(!parseConfig(a+"game com.dd 40 30 efficiency",c));
    assert(!parseConfig("v 2\nmode off\nreplay 0\ngame com.dd 40 30 power extra",c));
    assert(!updateProfile(c.games,"com.abc.x","91","72",&bad)&&c.games.at("com.abc.x").objective==e);
    assert(configJson(c).find("\"objective\":\"efficiency\"")!=Str::npos);
    assert(updateProfile(c.games,"com.abc.x","90","72",&p)&&encode(c)==a&&c.cue);
    c.cue=false;assert(encode(c).rfind("v 3\n",0)==0&&parseConfig(encode(c),c)&&!c.cue);
    assert(!parseConfig(a+"cue 0\n",c));
    assert(!parseConfig(encode(c)+"cue 1\n",c));
    assert(configJson(c).find("\"cue\":false")!=Str::npos);
    c.cue=true;assert(encode(c)==a);
    assert(!pkgok("com.foo;id") && !pkgok("a.x|y") && !pkgok("com..foo"));
    assert(pkgok("com.tencent.tmgp.sgame"));
    assert(thermLevel("HAL Ready: true\nIsStatusOverride: false\nThermal Status: 0") == 0);
    assert(thermLevel("HAL Ready: true\nIsStatusOverride: true\nThermal Status: 0") == -1);
    puts("PASS config and thermal boundaries");
}
void battery() {
    Cal cal;
    for (int t = 1; t <= 61; t++)cal.mark(int64_t(t) * 1000000000, 5000000LL-(t - 1) * 100, 360);
    assert(cal.scale == 1000);
    cal.mark(999000000000, 4800000, 360);
    assert(cal.scale == 0);
    for (int t = 1; t <= 61; t++)cal.mark(int64_t(t) * 1000000000, 6000000LL-(t - 1) * 100, 360000);
    assert(cal.scale == 1);
    std::vector<PPoint> p;
    for (int i = 0; i <= 10; i++)p.push_back({int64_t(i) * 1000000000, 2000. + i * 30, 311, 500, 1});
    auto x = integrate(p, 500000000, 8500000000, 16666667, 0, true);
    assert(x.group && x.source==1 && x.span_ns==8000000000ULL && std::abs(x.mw-2135.)<1.e-6);
    assert(std::abs(x.mj-17080.)<1.e-6);
    const auto other=integrate(p,500000000,8500000000,16666668,0,true);
    assert(other.group && other.group!=x.group);
    auto nonmono=p;nonmono[4].ns=nonmono[3].ns;
    assert(!integrate(nonmono,0,8500000000,16666667,0,true).group);
    assert(!integrate(p, -1, 8500000000, 16666667, 0, true).group);
    assert(!integrate(p, 0, 8500000000, 16666667, 0, false).group);
    auto q = p;
    q[4].light = 501;
    assert(!integrate(q, 0, 8500000000, 16666667, 0, true).group);
    q = p;
    q[6].source = 0;
    assert(!integrate(q, 0, 8500000000, 16666667, 0, true).group);
    q = p;
    q[5].temp = 335;
    assert(!integrate(q, 0, 8500000000, 16666667, 0, true).group);
    assert(!integrate(p, 0, 8500000000, 16666667, 3, true).group);
    puts("PASS mA/uA calibration + exact trapezoidal window and comparability guards");
}
int main() {
    char t[] = "/tmp/smartfas-test-XXXXXX";
    assert(mkdtemp(t));
    config();
    ledger(Str(t) + "/journal");
    battery();
    std::filesystem::remove_all(t);
}
