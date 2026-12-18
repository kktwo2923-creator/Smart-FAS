#define SFAS_SESSION_FIXTURE 1
#include "../native/app/session.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace sf;
namespace sf {
int64_t fixtureNow = 100000000000LL;
}
static bool focused = true;
static int mode=0;
static int64_t latestFrame=0;
static uint32_t realKHz[2]={2000000,2000000};
static uint32_t opp[] = {1000000, 2000000, 3000000, 4000000, 5000000}, ids[] = {0, 6};
extern "C" {
    sfas_probe_rc sfas_topology_read(const char*, sfas_probe_topology**out, sfas_probe_error*) {
        static sfas_probe_topology top{};
        static sfas_probe_policy pol[2] {};
        top.policy_count = 2;
        top.policies = pol;
        static sfas_probe_cpu_info cpus[2]{};
        cpus[0].cpu=0;cpus[1].cpu=6;
        cpus[0].capacity.value=762;cpus[1].capacity.value=1024;
        top.cpus=cpus;top.cpu_count=2;
        for (int i = 0; i < 2; i++) {
            auto&p = pol[i];
            p.id = ids[i];
            p.related_cpus.values = {1, &ids[i]};
            p.affected_cpus = p.related_cpus;
            p.opp_khz.values = {5, opp};
            p.min_khz.value = opp[0];
            p.max_khz.value = opp[4];
        }
        *out = &top;
        return SFAS_PROBE_OK;
    }
    void sfas_topology_free(sfas_probe_topology*) {} sfas_probe_rc sfas_freq_open(sfas_probe_freq_monitor**m, sfas_probe_error*) {
        *m = (sfas_probe_freq_monitor*)1;
        return SFAS_PROBE_OK;
    }
    void sfas_freq_close(sfas_probe_freq_monitor*) {} sfas_probe_rc sfas_freq_read(sfas_probe_freq_monitor*, uint32_t cpu, sfas_probe_freq_sample * x, sfas_probe_error*) {
        const int idx=cpu==6?1:0;
        uint64_t stamp=uint64_t(latestFrame>0?latestFrame:mono());
        if(mode==6 && realKHz[idx]>1000000) stamp-=12*S;
        if(mode==10 && idx==0)stamp-=2*S;
        *x = {100, stamp, realKHz[idx]};
        return SFAS_PROBE_OK;
    }
    sfas_fstatus sfas_frames_guard(const char *const * allow, size_t n, char pkg[SFAS_PKG_CAP]) {
        if (n && focused) {
            std::strcpy(pkg, allow[0]);
            return SFAS_F_OK;
        }
        return SFAS_F_DENIED;
    }
}
struct Sim: Session {
    using Session::Session;
    bool external=false;
    bool contended()const override{return external;}
    adapt::Health healthNow(int temp)override{return temp==311&&level==0 ? adapt::Health{"ok",0}:adapt::Health{"thermal",0};}
    int heat = 0;
    Str readThermal()override {
        return "Thermal Status: " + std::to_string(heat) + "\nIsStatusOverride: false\nHAL Ready: true";
    }
};
static void anchor(Session &s){
    auto &x=s.s;x.identity={"confirmed",s.g.pkg,uint32_t(getpid()),procStart(getpid()).value(),bootNs()};
    x.frameStatus="ok";x.id="101-1";assert(x.tracking.bind(x.identity,bootNs()));
    s.r.event("session_begin",x,"fixture");
}
static void one(const Str&dir, int scenario) {
    focused = true;
    fixtureNow += 10 * S;
    mode=scenario;latestFrame=0;realKHz[0]=realKHz[1]=1000000;
    uint64_t sequence=0;int64_t holdAt=0;
    std::filesystem::create_directories(dir + "/battery");
    std::filesystem::create_directories(dir + "/backlight/panel");
    Str root = dir + "/freq";
    SysIo io(root);
    for (auto id : ids) {
        auto p = root + "/policy" + std::to_string(id);
        std::filesystem::create_directories(p);
        assert(atomic(p + "/affected_cpus", std::to_string(id)));
        assert(atomic(io.path(id, false), "5000000\n"));
        assert(atomic(io.path(id, true), "1000000\n"));
    }
    auto put = [&](Str k, Str val) {
        std::ofstream(dir + "/battery/" + k) << val;
    };
    put("temp", "311");
    put("status", "Discharging");
    assert(atomic(dir + "/backlight/panel/actual_brightness", "512"));
    Config cfg;
    cfg.mode = scenario == 1 ? "observe" : "control";
    cfg.replay=scenario!=11;
    Profile g{"com.sample.game",scenario==7?75:60,50};
    if(scenario==9||scenario>=11)g.objective="efficiency";
    cfg.games[g.pkg]=g;
    Str raw = encode(cfg);
    assert(atomic(dir + "/config", raw));
    Recorder rec{dir};
    Ledger led(io, dir + "/owned", "eabc0000-abcd-1234-beef-123456789012");
    Sim s(dir,raw,led.boot,g,scenario!=1,cfg.replay,rec,led,nullptr);
    anchor(s);s.sysRoot = root;
    s.meter = Meter(dir + "/battery", dir + "/backlight");
    assert(s.prepare());
    int64_t present = fixtureNow;
    bool ok = true;
    int step=0,appliedEdges=0;
    for (; step < 2400; step++) {
        Pair a, b;
        assert(io.get(0, a) && io.get(6, b));
        int64_t old = present;
        fixtureNow += 400000000;
        int64_t interval = a.hi >= 2000000 && b.hi >= 3000000 ? 15000000 : 22000000;
        double w = (a.hi == 3000000 && b.hi == 3000000) ? 1850 : 2800 + (a.hi + b.hi) / 20000 + (a.lo + b.lo) / 18000;
        if(scenario>=9){
            const bool ref=a.hi==2000000&&b.hi==3000000&&a.lo==1000000&&b.lo==1000000;
            const bool faster=a.hi==3000000&&b.hi==3000000&&a.lo==1000000&&b.lo==1000000;
            if(ref){interval=15625000;w=2000;}
            else if(faster){interval=12500000;w=2080;}
            if((scenario==12&&s.s.windows>=2&&step%4==0)||(scenario==13&&s.hold&&!holdAt)){
                holdAt=mono();
                assert(atomic(dir+"/backlight/panel/actual_brightness","516"));
            }
        }
        put("power_now",std::to_string(int(w*1000)));
        sfas_frame_batch batch{};
        std::strcpy(batch.pkg, g.pkg.c_str());
        std::strcpy(batch.layer, "SurfaceView[com.sample.game/.Main](BLAST)#8");
        batch.refresh_period_ns = 8333333;
        if(scenario==8&&s.hold&&!holdAt)holdAt=mono();
        for(;;){int64_t d=interval;
            if(scenario==5||scenario==6){d=(sequence%50==0)?(b.lo>1000000?17857143:22222222):13888889;}
            if(scenario==7)d=16666666;
            if(scenario==8&&s.hold)d=34000000;
            if(present+d>mono())break;
            present+=d;batch.dt_ns[batch.n++]=d;++sequence;
        }
        realKHz[0]=uint32_t(a.lo);realKHz[1]=uint32_t(b.lo);
        latestFrame=present;
        assert(batch.n && present > old);
        batch.last_present_ns = present;
        if (scenario == 2 && a.hi != 5000000)focused = false;
        if (scenario == 3 && a.hi != 5000000)s.heat = 3;
        if (scenario == 4 && a.hi < 5000000) {
            std::ofstream(io.path(6, false)) << 4000000 << '\n';
        }
        s.s.identity.at=bootNs();ok=s.step(batch);
        if(s.firstChange){
            assert(ok&&s.s.applied>0&&s.s.checked>0&&s.ledger.validNow());
            ++appliedEdges;s.firstChange=false;
        }
        if(!ok||(s.hold&&scenario!=8&&scenario!=13)||(scenario==1&&s.s.windows>=1))break;
    }
    auto trace=rec.journal.logs();
    if(scenario==0){
        assert(appliedEdges==1&&trace.find("\"event\":\"cpu_applied\"")!=Str::npos);
        assert(trace.find("policy0=" )!=Str::npos&&trace.find("\"event\":\"holding\"")!=Str::npos);
    }
    if(scenario==1||scenario==7){
        assert(!appliedEdges&&trace.find("\"event\":\"cpu_applied\"")==Str::npos);
        if(scenario==1)assert(trace.find("\"event\":\"observe_ready\"")!=Str::npos);
    }
    if (scenario == 0) {
        assert(s.hold && s.s.grade=="measured_among_tested" && std::abs(s.s.verifiedMw-1850)<1);
        assert(std::abs(s.s.verifiedMpf-27.75)<.01 && s.s.energyPeers>0 && s.s.window.good());
        Pair a, b;
        assert(io.get(0, a) && io.get(6, b) && a.hi == 3000000 && b.hi == 3000000);
    }
    if (scenario == 1) {
        assert(ok && !s.hold && s.s.windows == 1 && s.s.avg >= 60 && s.s.low >= 50 && access(led.path.c_str(), F_OK) != 0);
    }
    if (scenario == 2)assert(!ok && s.s.reason == "foreground_or_driver_lost");
    if (scenario == 3)assert(!ok && s.s.reason == "thermal_limit");
    if (scenario == 4)assert(!ok && s.s.reason == "external_policy_change");
    if(scenario==5){assert(ok&&s.hold&&s.s.reproduced==1&&s.s.trials==1&&s.s.trialPolicy==6);}
    if(scenario==6){assert(!ok&&!s.hold&&!s.s.reproduced&&s.s.unconfirmed>=1&&s.s.reason=="floor_benefit_unproven");}
    if(scenario==7){assert(!ok&&s.s.reason=="regular_cadence_below_target"&&s.s.windows==2&&!s.s.trials);}
    if(scenario==8){assert(!ok&&s.s.grade=="none"&&s.s.reason=="sustained_shortfall"&&holdAt&&mono()-holdAt<=4*S);}
    if(scenario>=9&&scenario<=12){
        Pair a,b;
        assert(ok&&s.hold&&s.s.window.good()&&s.s.windowSource=="battery_power_now"&&io.get(0,a)&&io.get(6,b));
        assert(b.hi==3000000);
        if(scenario==9)assert(a.hi==3000000&&s.s.grade=="efficiency_compared"&&s.s.energyReason=="efficiency_win"&&std::abs(s.s.verifiedMpf-26)<.01&&std::abs(s.s.referenceMw-2000)<.1);
        if(scenario==10)assert(a.hi==2000000&&std::abs(s.s.verifiedMw-2000)<.1&&std::abs(s.s.verifiedMpf-31.25)<.01);
        if(scenario==11||scenario==12){
            assert(a.hi==2000000&&s.s.grade=="fps_feasible"&&std::isnan(s.s.verifiedMw)&&s.s.energyPeers==0);
            assert(s.s.energyReason==(scenario==11?"not_replay":"energy_not_verified"));
        }
        const auto snapshot=s.s.pack();
        assert(snapshot.find("\"window_mj_per_frame\":")!=Str::npos);
        assert(snapshot.find("\"objective\":\""+g.objective+"\"")!=Str::npos);
    }
    if(scenario==13)assert(!ok&&holdAt&&s.s.reason=="energy_conditions_changed"&&s.s.grade=="none"&&std::isnan(s.s.verifiedMpf)&&!s.s.window.good());
    assert(led.recover());
    Pair a, b;
    assert(io.get(0, a) && io.get(6, b) && a.lo == 1000000 && a.hi == 5000000 && b.lo == 1000000 &&
           b.hi == (scenario == 4 ? 4000000 : 5000000));
    printf("session=%d ticks=%d windows=%d last=%s state=%s grade=%s mW=%.1f\n", scenario, step, s.s.windows,
           s.s.reason.c_str(), s.s.state.c_str(), s.s.grade.c_str(), s.s.power);
}
#include "dynamic_session.inc"
int main() {
    char d[] = "/tmp/sfas-sessions-XXXXXX";
    assert(mkdtemp(d));
    for(int i=0;i<14;i++)one(Str(d)+"/"+std::to_string(i),i);
    for(int i=0;i<=22;i++)play(Str(d)+"/dynamic"+std::to_string(i),i);
    std::filesystem::remove_all(d);
    puts("PASS 14 legacy + 22 dynamic + 1 paired default session replays (not phone FPS/energy)");
}
