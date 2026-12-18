#pragma once
#include "hardware.hpp"
#include "power.hpp"
#include "../frames/sfas_frames.h"
#include "../tuner/pacing.hpp"
#include "../tuner/energy.hpp"
#include "live.hpp"
#include "cue.hpp"
#include "identity_evidence.hpp"
#include "assist.hpp"
#include "tracking.hpp"
#include "fast11.hpp"
#include "handover.hpp"
#include "coordination.hpp"
#include <memory>
namespace sf {
constexpr int64_t S = 1000000000LL;
inline volatile sig_atomic_t quit = 0;
inline const char *phaseName(sfas_phase p) {
    const char*n[] = {"baseline", "coarse_down", "fine_up", "floor_up", "verify", "recover", "cooldown", "hold", "restore", "same_limits_recheck", "floor_reference_a", "floor_repeat_b"};
    return unsigned(p) < sizeof(n)/sizeof(*n) ? n[p] : "unknown";
}
inline const char *stopName(sfas_stop x) {
    const char*n[] = {"none", "complete", "budget", "thermal", "bad_windows", "baseline_fail", "external", "regular_cadence_below_target", "floor_benefit_unproven", "pacing_changed"};
    return unsigned(x) < sizeof(n)/sizeof(*n) ? n[x] : "unknown";
}
struct Snap {
    Str state="idle",reason,pkg,phase,grade="none",limits="[]",reports="[]";
    Str id,cue="none";
    bool foregroundRecognized=false;
    Str controlGate="unconfirmed",frameStatus="not_sampled";
    bool hudEnabled=false,hudPassed=false;
    unsigned hudLayers=0;
    Str hudReason="none",controlWait="none";
    TrackGate tracking;
    adapt::FastBudget fast;
    unsigned fastReleases=0;
    Str trackingFields()const{
        return ",\"tracking_state\":"+json(trackName(tracking.state))+
          ",\"fast_signal\":"+json(fast.reason)+",\"fast_single_ratio\":"+num(fast.one)+
          ",\"fast_five_ratio\":"+num(fast.five)+",\"fast_releases\":"+std::to_string(fastReleases)+
          ",\"tracking_reason\":"+json(tracking.reason)+",\"tracking_intervals\":"+std::to_string(tracking.intervals)+
          ",\"queue_fresh\":"+(tracking.queueFresh?"true":"false")+",\"present_fresh\":"+(tracking.presentFresh?"true":"false");
    }
    Str hudFields()const{
        return Str(",\"hud_enabled\":")+(hudEnabled?"true":"false")+",\"hud_passed\":"+
          (hudPassed&&controlGate=="clear"?"true":"false")+",\"hud_layers\":"+std::to_string(hudLayers)+
          ",\"hud_reason\":"+json(hudReason)+",\"control_wait\":"+json(controlWait);
    }
    AppEvidence identity;
    adapt::Stats assist;
    void foreground(const sfas_foreground &f){
        foregroundRecognized=*f.pkg;
        pkg=f.pkg;hudEnabled=f.hud_enabled!=0;hudPassed=f.hud_passed!=0;hudLayers=f.hud_layers;
        hudReason=*f.hud_reason?f.hud_reason:"none";
        controlGate=f.gate==SFAS_GATE_CLEAR?"clear":f.gate==SFAS_GATE_OVERLAY?"overlay":"unconfirmed";
    }
    unsigned applied=0;
    uint64_t tag=0;
    int64_t checked=0;
    double avg = NAN, low = NAN, power = NAN;
    Str objective, windowSource="none", windowPhase, energyReason="none";
    sfas_energy::Totals window;
    double verifiedMpf=NAN, verifiedFpj=NAN, verifiedMw=NAN, referenceMw=NAN;
    unsigned energyPeers=0;
    void clearVerified() {
        verifiedMpf=verifiedFpj=verifiedMw=referenceMw=NAN;
        energyPeers=0;
        energyReason="none";
    }
    size_t frames = 0;
    int windows = 0;
    bool ebpf = false;
    Str pacingKind="unknown", response="none";
    double latePct=NAN,medianMs=NAN;
    int quarters=-1, trialPolicy=-1;
    unsigned trials=0, reproduced=0, rejected=0, unconfirmed=0, rechecks=0;
    Str pack()const {
        return "{\"state\":" + json(state) + ",\"reason\":" + json(reason) + ",\"package\":" + json(pkg) + ",\"phase\":" + json(
                   phase) + ",\"grade\":" + json(grade) + ",\"avg_fps\":" + num(avg) + ",\"low1_fps\":" + num(
                   low) + ",\"battery_mw\":" + num(power) + ",\"frames\":" + std::to_string(frames) + ",\"windows\":" + std::to_string(
                   windows) + ",\"ebpf_attached\":" + (ebpf ? "true" : "false") + ",\"policy_limits_khz\":" + limits +
               ",\"driver_events_by_policy\":" + reports + ",\"pacing\":" + json(pacingKind) + ",\"median_present_ms\":" + num(medianMs) +
               ",\"tail_quarters\":" + (quarters<0?"null":std::to_string(quarters)) + ",\"over_low_budget_pct\":" + num(latePct) +
               ",\"floor_response\":" + json(response) + ",\"trial_policy\":" + (trialPolicy<0?"null":std::to_string(trialPolicy)) +
               ",\"floor_trials\":" + std::to_string(trials) + ",\"floor_reproduced\":" + std::to_string(reproduced) +
               ",\"floor_rejected\":" + std::to_string(rejected) + ",\"floor_inconclusive\":" + std::to_string(unconfirmed) +
               ",\"transient_rechecks\":" + std::to_string(rechecks) + ",\"objective\":"+(objective.empty()?"null":json(objective)) +
               ",\"window_phase\":"+(windowPhase.empty()?"null":json(windowPhase))+
               ",\"window_source\":"+json(windowSource)+",\"window_power_mw\":"+num(window.mw())+
               ",\"window_energy_mj\":"+num(window.good()?window.mj:NAN)+",\"window_mj_per_frame\":"+num(window.perFrame())+
               ",\"window_frames_per_joule\":"+num(window.framesPerJoule())+",\"window_energy_frames\":"+std::to_string(window.frames)+
               ",\"verified_mj_per_frame\":"+num(verifiedMpf)+",\"verified_frames_per_joule\":"+num(verifiedFpj)+
               ",\"verified_power_mw\":"+num(verifiedMw)+",\"reference_power_mw\":"+num(referenceMw)+
               ",\"energy_peers\":"+std::to_string(energyPeers)+",\"energy_reason\":"+json(energyReason)+
               ","+identity.fields(bootNs())+",\"frame_status\":"+json(frameStatus)+
               ",\"foreground_recognized\":"+(foregroundRecognized?"true":"false")+",\"control_gate\":"+json(controlGate)+hudFields()+trackingFields()+
               ",\"cue\":"+json(cue)+",\"session_id\":"+(id.empty()?"null":json(id))+
               ",\"monotonic_ns\":"+std::to_string(mono())+assist.pack()+"}";
    }
};
struct Recorder {
    Str dir,live;
    Worker worker;
    Journal journal;
    int64_t last=0,visited=0,lastSave=0,lastFrameEvent=0;
    uint64_t generation=0;
    LastGame lastGame;
    bool dirty=false;
    Str frameEvent;
    explicit Recorder(Str path,Worker w={},Str fast={}):dir(std::move(path)),live(std::move(fast)),worker(std::move(w)),journal(dir){}
    void flushGame(){
        if(dirty&&lastGame.when>0&&atomic(dir+"/last_game",lastGame.encode(),false)){
            dirty=false;lastSave=bootNs();
        }
    }
    void resetIdentity(){flushGame();visited=0;generation=0;frameEvent.clear();lastFrameEvent=0;}
    void noteGame(const Snap &s,int64_t now){
        const auto &a=s.identity;
        if(!a.confirmed(now)){
            if(a.state=="not_target"&&a.fresh(now))resetIdentity();
            return;
        }
        const bool transition=!visited||now<visited||now-visited>5000000000LL||lastGame.pkg!=a.pkg||
             lastGame.pid!=a.pid||generation!=a.generation;
        const Str frame=s.pkg.empty()||s.pkg==a.pkg?s.frameStatus:"foreground_unproven";
        const Str gate=s.pkg.empty()||s.pkg==a.pkg?s.controlGate:"unconfirmed";
        const bool applied=s.pkg==a.pkg&&s.applied>0&&s.checked>0&&now>=s.checked&&now-s.checked<=controlTtl;
        if(transition){
            flushGame();lastGame={};lastGame.pkg=a.pkg;lastGame.pid=a.pid;generation=a.generation;frameEvent.clear();
            journal.put({"game_identity",a.pkg,"recognized","identity","","visible_apps_pid="+std::to_string(a.pid),s.id,NAN,NAN,0,false});
        }
        visited=now;const bool firstApplied=applied&&!lastGame.applied;
        const bool newFrame=lastGame.frame!=frame||lastGame.gate!=gate;
        if(safeGate(gate)&&safeFrameStage(frame)){
            lastGame.frame=frame;lastGame.gate=gate;lastGame.applied|=applied;
            if(transition||firstApplied||newFrame){lastGame.when=epochMs();dirty=true;}
        }
        if(frame!="ok"&&frame!="not_sampled"&&frameEvent!=frame&&
           (transition||!lastFrameEvent||now-lastFrameEvent>=10000000000LL)){
            journal.put({"frame_wait",a.pkg,s.state,s.phase,frame,"control_gate="+gate,s.id,NAN,NAN,0,false});
            frameEvent=frame;lastFrameEvent=now;
        }
        if(transition||firstApplied||now-lastSave>=10000000000LL)flushGame();
    }
    void put(const Snap &s,bool force=false){
        noteGame(s,bootNs());
        const auto now=bootNs();
        if(!force && now>=last && now-last<850000000)return;
        // Even if numbers repeat, renew the RAM snapshot; do not wake flash
        // continuously. Only events and the ownership ledger are persistent.
        const Str payload=s.pack();
        if(live.empty()){(void)atomic(dir+"/status",payload+"\n",false);last=now;return;}
        if(atomic(live+"/state",wrapper({worker,now,s.checked,s.applied,payload,s.tag}),false))last=now;
    }
    void event(const char *kind,const Snap &s,const Str &detail={}){
        journal.put({kind,s.pkg,s.state,s.phase,s.reason,detail,s.id,s.avg,s.low,s.applied,s.applied>0});
    }
};
using Tune = std::unique_ptr<sfas_tuner, decltype(&sfas_tuner_destroy)>;
struct Session {
    Str dir, raw, boot, sysRoot = "/sys/devices/system/cpu/cpufreq";
    virtual ~Session() = default;
    Profile g;
    adapt::Loop loop;
    bool active, replay;
    Recorder &r;
    Ledger &ledger;
    sfas_frames*frames;
    Device d;
    std::vector<Domain> v;
    Meter meter;
    std::vector<PPoint> watts;
    Tune tuner{nullptr, sfas_tuner_destroy};
    sfas_config cfg{};
    sfas_candidate cand{};
    Snap s;
    std::vector<uint64_t> dt;
    int64_t start = 0, end = 0, after = 0, clock0 = 0, thermalAt = 0, ticketAt = 0, sameHint = 0;
    int64_t refPeriod=0;
    int level=-1,referenceTherm=-1,holdMiss=0,baseTemp=-1;
    Str layer;
    bool armed=false,hold=false,trialWindow=false,narrowed=false;
    bool everApplied=false,firstChange=false;
    void clearApplied(){s.applied=0;s.tag=0;s.checked=0;}
    void confirmApplied(){
        unsigned n=0;
        for(const auto &b:ledger.v)n+=(b.base.lo!=b.last.lo)+(b.base.hi!=b.last.hi);
        s.applied=n;s.tag=n?limitsTag(ledger.v):0;s.checked=n?bootNs():0;
    }
    uint32_t reportMask=0;
    uint64_t holdingEnergyGroup=0;
    void feedback() {
        sfas_feedback f{};
        if(!tuner || sfas_tuner_feedback(tuner.get(),&f)!=SFAS_OK)return;
        const char *const labels[]={"none","testing","reproduced","not_reproduced","driver_unconfirmed","interrupted"};
        s.response=unsigned(f.response)<sizeof(labels)/sizeof(*labels)?labels[f.response]:"unknown";
        s.trials=f.trials; s.reproduced=f.reproduced; s.rejected=f.rejected;
        s.unconfirmed=f.inconclusive; s.rechecks=f.transient_rechecks;
        s.trialPolicy=f.domain_index>=0 && size_t(f.domain_index)<v.size()?int(v[f.domain_index].id):-1;
        trialWindow=f.response==SFAS_RESPONSE_TESTING && (cand.phase==SFAS_FLOOR||cand.phase==SFAS_FLOOR_REPEAT);
    }
    Session(Str a, Str b, Str id, Profile p, bool act, bool re, Recorder&rec, Ledger&l, sfas_frames*f): dir(std::move(a)),
        raw(std::move(b)), boot(std::move(id)), g(std::move(p)), loop(g), active(act), replay(re), r(rec), ledger(l), frames(f) {
        s.pkg=g.pkg;s.foregroundRecognized=true;s.controlGate="clear";
        s.objective=g.objective;
        auto &a9=s.assist;
        a9.features=g.features;a9.requested=a9.target=g.target;a9.options=g.options;
        if(!active)a9.health={"observe",NAN};
        if(g.features&Dynamic)a9.action=replay?"replay":act?"learning":"observe";
        if(g.features&QueueFrames)a9.queue="waiting";
        s.state=act?"tuning":"observe";
        if(!replay)s.energyReason="not_replay";
        else if(!active)s.energyReason="observe_only";
    }
    void verifiedEnergy() {
        sfas_energy_result e{};
        if(!replay||sfas_tuner_energy(tuner.get(),&e)!=SFAS_OK)return;
        const char *const names[]={"none","no_comparable_pair","power_first","efficiency_win","power_guard","noise_tie","energy_not_verified"};
        s.energyReason=unsigned(e.reason)<sizeof(names)/sizeof(*names)?names[e.reason]:"energy_not_verified";
        s.verifiedMpf=e.mj_per_frame;
        s.verifiedFpj=e.frames_per_joule;
        s.verifiedMw=e.verified_power_mw;
        s.referenceMw=e.reference_power_mw;
        s.energyPeers=e.peers;
        holdingEnergyGroup=e.group;
    }
    void invalidateEnergy() {
        s.clearVerified();
        s.window={};
        s.windowSource="none";
        s.windowPhase.clear();
        s.power=NAN;
        if(!replay)s.energyReason="not_replay";
        else if(!active)s.energyReason="observe_only";
        else s.energyReason="energy_not_verified";
    }
    bool readyAnnounced=false;
    virtual bool contended()const {return competingWriter();}
    bool sameApp()const{return s.tracking.same(s.identity,bootNs())&&procStart(s.identity.pid)==s.identity.generation;}
    bool healthBeforeRequest(){
        const auto fresh=meter.sample();
        if(!healthPass(fresh.temp,true)){
            s.controlWait=s.assist.health.why;return fail("guard_blocked");
        }
        return true;
    }
    bool readyNow(){
        if(!active||!armed||!s.ebpf||!s.foregroundRecognized||s.controlGate!="clear"||s.frameStatus!="ok"||
           !sameApp()||!s.tracking.ready(true,mono()))return false;
        if(!readyAnnounced){
            r.event("control_ready",s,"window+identity+driver+policy; no write implied");
            readyAnnounced=true;
        }
        return true;
    }
    bool fail(Str why) {
        s.tracking.reset("lost");s.fast.clear();
        s.reason=std::move(why);
        if(s.reason=="external_policy_change")s.controlWait="external";
        else if(s.reason=="no_driver_events"||s.reason=="driver_read_failed")s.controlWait="driver";
        else if(s.reason.find("thermal")==0||s.reason.find("battery_temperature")==0)s.controlWait="thermal";
        if(s.reason=="foreground_overlay")s.controlGate="overlay";
        if(s.reason=="foreground_unproven"||s.reason=="not_allowlisted"||s.reason=="other_foreground"||
           s.reason=="foreground_or_driver_lost"||s.reason=="system_read_failed"){
            s.foregroundRecognized=false;s.controlGate="unconfirmed";
        }
        if(tuner){sfas_tuner_abort(tuner.get());feedback();}
        invalidateEnergy();
        clearApplied();
        s.grade="none";
        return false;
    }
    bool enabled()const {
#ifndef SFAS_SESSION_FIXTURE
        if(!diskCurrent(moduleBin))return false;
#endif
        return !quit && read(dir + "/config") == trim(raw) && access("/data/adb/modules/ktwo_smartfas/disable", F_OK) != 0 &&
               access("/data/adb/modules/ktwo_smartfas/remove", F_OK) != 0;
    }
    bool guard() {
#ifndef SFAS_SESSION_FIXTURE
        if(frames)return sfas_frames_recheck(frames,g.pkg.c_str())==SFAS_F_OK;
#endif
        char p[SFAS_PKG_CAP] {};
        const char*allow = g.pkg.c_str();
        return sfas_frames_guard(&allow, 1, p) == SFAS_F_OK && g.pkg == p;
    }
    virtual Str readThermal() {
        return thermalDump();
    }
    bool thermal(bool force) {
        if (!force && mono() - thermalAt < 3 * S)return true;
        level = thermLevel(readThermal());
        thermalAt = mono();
        if (!active)return true;
        if (level < 0)return fail("thermal_status_unknown");
        if (level >= 2)return fail("thermal_limit");
        if (referenceTherm < 0)referenceTherm = level;
        else if (referenceTherm != level)return fail("thermal_band_changed");
        return true;
    }
    bool platform() {
        for (const auto&p : v) {
            Str base = sysRoot + "/policy" + std::to_string(p.id) + "/";
            Lines cp(read(base + "affected_cpus"));
            std::vector<uint32_t> online;
            uint32_t n;
            while (cp >> n)online.push_back(n);
            if (!cp.eof() || online != p.online)return fail("cpu_online_changed");
        }
        return true;
    }
    bool driver(int64_t since) {
        std::vector<uint64_t> counts;
        if (!s.ebpf || !eventsHealthy(d, v, since, counts))return false;
        Str x = "[";
        for (auto c : counts) {
            if (x.size() > 1)x += ',';
            x += std::to_string(c);
        }
        s.reports = x + "]";
        return true;
    }
    void clearWindow(int64_t ns) {
        dt.clear();
        reportMask=0;
        watts.clear();
        retainPower(watts, meter.sample());
        start = end = 0;
        after = ns;
        ticketAt = mono();
    }
    bool showLimits() {
        Str a = "[";
        for (const auto &p : v) {
            Pair x;
            if (!ledger.io.get(p.id, x))return fail("policy_read_failed");
            if (a.size() > 1)a += ',';
            a += "{\"policy\":" + std::to_string(p.id) + ",\"min\":" + std::to_string(x.lo) + ",\"max\":" + std::to_string(
                x.hi) + "}";
        }
        s.limits = a + "]";
        return true;
    }
    bool next() {
        if (sfas_tuner_next(tuner.get(), &cand) != SFAS_OK)return fail("candidate_error");
        s.phase = phaseName(cand.phase);
        feedback();
        if (cand.phase == SFAS_RESTORE)return fail("target_not_confirmed");
        std::vector<Pair>to;
        for (size_t i = 0; i < v.size(); i++) {
            if (cand.min_idx[i] >= v[i].opp.size() || cand.max_idx[i] >= v[i].opp.size())return fail("candidate_invalid");
            to.push_back({v[i].opp[cand.min_idx[i]], v[i].opp[cand.max_idx[i]]});
        }
        if (!enabled() || !thermal(true) || !platform())return fail(s.reason.empty() ? "state_changed" : s.reason);
        if (!driver(clock0) || !guard()) {
            return fail("foreground_or_driver_lost");
        }
        // Replay stays strict. A candidate that changes limits is not a
        // recovery and must still belong to this foreground generation.
        bool proposal=false;
        for(size_t i=0;i<to.size();++i)proposal|=to[i]!=v[i].base;
        if(proposal){
            if(contended())return fail("external_policy_change");
            if(!healthBeforeRequest())return false;
            if(!readyNow())return fail("assist_evidence_lost");
        }
        if(!commitLimits(to,true))return false;
        clearWindow(mono()+1200000000);
        return true;
    }
    bool commitLimits(const std::vector<Pair> &to,bool allowCue){
        // Recheck the config and owned snapshot immediately before writing.
        if(!active||to.size()!=ledger.v.size())return fail("candidate_invalid");
        bool changed=false,request=false;
        for(size_t i=0;i<to.size();++i){
            changed|=to[i]!=ledger.v[i].last;
            request|=to[i]!=ledger.v[i].last&&to[i]!=ledger.v[i].base;
        }
        if(request&&contended())return fail("external_policy_change");
        if(request&&(!readyAnnounced||s.tracking.state!=TrackState::control_ready||
              !s.tracking.same(s.identity,bootNs())||!s.tracking.ready(true,mono())||
              procStart(s.identity.pid)!=s.identity.generation))return fail("assist_evidence_lost");
        if(changed){
            Snap transition=s;
            transition.checked=0;
            r.put(transition,true);
        }
        if (!enabled() || !ledger.apply(to)) {
            return fail(ledger.error.empty() ? "state_changed" : ledger.error);
        }
        narrowed=false;
        for(size_t i=0;i<v.size();i++)narrowed|=(to[i]!=v[i].base);
        if(!showLimits()||!ledger.validNow())return fail(ledger.error.empty()?"policy_read_failed":ledger.error);
        confirmApplied();
        if(changed){
            if(!s.applied)s.tracking.ready(false,mono());
            s.controlWait=narrowed?"none":"tracking";
            Str detail;
            for(const auto &b:ledger.v){if(!detail.empty())detail+=';';detail+="policy"+std::to_string(b.id)+"="+
                std::to_string(b.last.lo)+".."+std::to_string(b.last.hi)+" kHz";}
            r.event(s.applied?"cpu_applied":"recovery",s,detail);
            r.put(s,true);
            if(s.applied&&!everApplied){
                everApplied=true;firstChange=allowCue;
                if(!allowCue && s.cue=="pending")s.cue="none";
            }
        }
        return true;
    }
#include "session_dynamic.inc"
    bool prepare() {
        clock0 = mono();
        if (!d.topo() || !getDomains(d, v))return fail("topology_or_native_opps_missing");
        s.ebpf = d.start();
        if (active && !s.ebpf)return fail("ebpf_attach_failed: " + Str(d.err.detail));
        if (!thermal(true))return false;
        ledger.v.clear();
        std::vector<sfas_policy> pol;
        for (const auto&p : v) {
            ledger.v.push_back({p.id, p.base, p.base});
            pol.push_back({p.opp.data(), uint16_t(p.opp.size()), 0, uint16_t(p.opp.size() - 1)});
        }
        if(active&&!ledger.pin())return fail(ledger.error.empty()?"node_identity_changed":ledger.error);
        sfas_config_default(&cfg,g.target,g.low);
        cfg.objective=g.objective=="efficiency"?SFAS_OBJECTIVE_EFFICIENCY:SFAS_OBJECTIVE_POWER;
        cfg.min_frames=300;
        cfg.min_duration_ns = 6 * S;
        if(dynamicMode()){
            loop.prime=adapt::primeDomain(d.t,v);
            if(loop.prime>=0)s.assist.prime=int(v[loop.prime].id);
        }
        if (active && !dynamicMode()) {
            tuner.reset(sfas_tuner_create(&cfg, pol.data(), v.size()));
            if (!tuner)return fail("tuner_init_error");
        }
        clearWindow(clock0);
        s.phase = active ? "waiting_driver_events" : "observation";
        s.controlWait=active?"driver":"observe";
        if (!showLimits())return false;
        r.put(s, true);
        return true;
    }
    bool collect(const sfas_frame_batch& b) {
        int64_t sum = 0;
        for (size_t j = 0; j < b.n; j++) {
            if (b.dt_ns[j] <= 0 || b.dt_ns[j] > 10 * S)return fail("bad_present_interval");
            sum += b.dt_ns[j];
        }
        int64_t t = b.last_present_ns - sum;
        for (size_t j = 0; j < b.n; j++) {
            auto prev = t;
            t += b.dt_ns[j];
            if (prev < after)continue;
            if (!dt.empty() && prev != end)return fail("noncontiguous_window");
            if (dt.empty())start = prev;
            dt.push_back(uint64_t(b.dt_ns[j]));
            end = t;
        }
        return dt.size() <= SFAS_MAX_WINDOW_FRAMES || fail("window_overflow");
    }
    // Rebase only a non-participating, never-owned domain. No other process's
    // value becomes an entitlement to restore or to raise a frequency.
    bool passiveBaseline(){
        if(!dynamicMode()||!active||!armed||narrowed||everApplied||loop.control.inPulse()||ledger.in!=-1||
           loop.leader.index<0||ledger.v.size()!=v.size()||access(ledger.path.c_str(),F_OK)==0||errno!=ENOENT)return true;
        bool changed=false;
        for(size_t i=0;i<v.size();++i){
            auto &b=ledger.v[i];Pair live;Nodes nodes;
            if(!ledger.io.inspect(b.id,live,nodes)||nodes!=b.nodes)return fail("node_identity_changed");
            if(live==b.last)continue;
            if(int(i)==loop.leader.index||b.base!=b.last||live.lo<=0||live.lo>live.hi||live.hi>10000000)
                return fail("external_policy_change");
            // Never widen the set of candidate OPPs. A newly constrained
            // passive domain cannot take part in a later rescue or migration.
            b.base=b.last=live;v[i].base=live;v[i].opp.clear();changed=true;
            if(int(i)==loop.prime){loop.prime=-1;s.assist.prime=-1;}
        }
        if(changed){
            if(!rebased)r.event("rebase",s,"passive domain changed; excluded for this session");
            rebased=true;
            if(!showLimits())return false;
        }
        return true;
    }
    bool rebased=false;
    bool step(const sfas_frame_batch&b) {
        if (!enabled())return fail("configuration_or_lifecycle_changed");
        if (g.pkg != b.pkg)return fail("other_foreground");
        if(!b.n || b.n>SFAS_BATCH_CAP || b.last_present_ns<=0 || b.last_present_ns>mono())return fail("bad_present_interval");
        if(!sameApp())
            return fail("assist_evidence_lost");
        // First acquisition batch was already ingested by Discovery.
        if(layer.empty()&&s.tracking.last==b.last_present_ns && s.tracking.presentFresh){
            if(!s.tracking.clear||s.tracking.layer!=b.layer||s.tracking.period!=b.refresh_period_ns)return fail("foreground_unproven");
        }else{
            sfas_foreground f{};
            if(s.controlGate!="clear"||!s.foregroundRecognized||s.frameStatus!="ok")return fail("foreground_unproven");
            std::strcpy(f.pkg,g.pkg.c_str());f.frame_readable=1;f.gate=SFAS_GATE_CLEAR;
            f.hud_enabled=s.hudEnabled;f.hud_passed=s.hudPassed;
            if(s.hudReason.size()>=sizeof(f.hud_reason))return fail("foreground_unproven");
            std::strcpy(f.hud_reason,s.hudReason.c_str());
            if(!s.tracking.bind(s.identity,bootNs())||!s.tracking.presentation(b,f,mono())||!s.tracking.clear)return fail("foreground_unproven");
        }
        if (layer.empty()) {
            layer = b.layer;
            refPeriod=b.refresh_period_ns;
        }
        if(dynamicMode())s.assist.working=adapt::goals(s.assist.target,g.low,refPeriod,g.options);
        if(layer!=b.layer||b.refresh_period_ns!=refPeriod||refPeriod<3000000||refPeriod>100000000)
            return fail("display_or_layer_changed");
        if (!thermal(false))return false;
        auto sample = meter.sample();
        retainPower(watts, sample);
        if (active && sample.temp >= 430)return fail("battery_temperature_high");
        if (sample.temp >= 0 && baseTemp < 0)baseTemp = sample.temp;
        if (active && sample.temp >= 0 && baseTemp >= 0 &&
                std::abs(sample.temp - baseTemp) > 25)return fail("battery_temperature_drift");
        if(active&&contended())return fail("external_policy_change");
        if(!passiveBaseline())return false;
        if (active && (!ledger.validNow() ||
                       !platform()))return fail(ledger.error.empty() ? "platform_changed" : ledger.error);
        if(active)confirmApplied();
        if(g.features&QueueFrames){
            if(loop.queue.rate.present!=b.last_present_ns)loop.queue.poll(s.identity,g.pkg,b,s.assist);
            s.tracking.submit(loop.queue.latest,mono());
        }
        if (active && !armed) {
            if (!driver(clock0)) {
                if (mono() - clock0 > 8 * S)return fail("no_driver_events");
                return true;
            }
            armed = true;s.controlWait="stabilizing";
            if(!dynamicMode())return next();
            s.phase="adaptive";clearWindow(mono());r.put(s,true);return true;
        }
        if (!collect(b))return false;
        if(dynamicMode()&&!dynamicStep(b,sample.temp))return false;
        if(active && armed && trialWindow && !dt.empty() && !reportMask)
            reportMask |= witnessed(d,v,cand,start,end,s.trialPolicy);
        if (active && armed && !dynamicMode() && narrowed && pacing::sustainedLoss(dt.data(),dt.size(),g.target*(hold?1.:.875))) {
            s.grade="none";
            return fail("sustained_shortfall");
        }
        if (dt.size() < cfg.min_frames || end - start < (int64_t)cfg.min_duration_ns) {
            if (mono() - ticketAt > 35 * S)return fail("too_few_contiguous_frames");
            r.put(s);
            return true;
        }
        if(dynamicMode() && loop.control.inPulse() && !unwindDynamic(true))return false;
        if (!thermal(true))return false;
        if (s.ebpf && active && !driver(clock0))return fail("driver_read_failed");
        if (!active && s.ebpf)(void)driver(clock0);
        sfas_metrics met{};
        if (sfas_measure_frames(dt.data(), dt.size(), &met) != SFAS_OK)return fail("metrics_error");
        auto power=integrate(watts,start,end,b.refresh_period_ns,level,true);
        s.windowPhase=s.phase;
        s.avg=met.avg_fps;
        s.low = met.low1_fps;
        s.frames = met.frames;
        const auto limits=dynamicMode()?s.assist.working:adapt::Goals{double(g.target),double(g.low)};
        auto pr=pacing::assess(dt.data(),dt.size(),limits.avg,limits.low,s.avg,s.low,uint64_t(b.refresh_period_ns));
        s.pacingKind=pacing::name(pr.kind); s.medianMs=pr.median_ns/1.e6;
        s.quarters=int(pr.tail_quarters); s.latePct=pr.late_pct;
        s.window={};
        s.windowSource="none";
        if(power.group && power.span_ns==met.duration_ns && s.window.add(power.mj,power.span_ns,met.frames))
            s.windowSource=powerSource(power.source);
        else power={};
        s.power=s.window.mw();
        if(!replay)power={};
        r.event("window",s,"frames="+std::to_string(met.frames)+"; targets="+std::to_string(g.target)+"/"+std::to_string(g.low)+
            "; effective="+std::to_string(s.assist.target)+"; dual_pass="+(pacing::targetsMet(s.avg,s.low,g.target,g.low)?"yes":"no")+"; mW="+num(s.power)+
            (g.features?"; main="+(s.assist.main<0?Str("unknown"):std::to_string(s.assist.main))+"; pid="+num(s.assist.pid)+
                "; guard_avg="+num(limits.avg)+"; guard_low="+num(limits.low)+
                "; rescue="+std::to_string(s.assist.rescues)+"; queue="+s.assist.queue+"; submit="+num(s.assist.submit):Str()));
        if (!active) {
            s.phase="observation";
            s.windows++;
            if(s.windows==1)r.event("observe_ready",s,"read_only");
            r.put(s,true);
            clearWindow(mono());
            return true;
        }
        if(dynamicMode()){
            // A mixed-limits window is telemetry, not a verified candidate.
            s.windows++;s.grade="none";
            if(narrowed&&!pacing::targetsMet(s.avg,s.low,limits.avg,limits.low)){
                if(!unwindDynamic())return false;
                loop.control.resetVotes();loop.control.lastChange=mono();
            }
            r.put(s,true);clearWindow(mono());return true;
        }
        if(hold) {
            if(holdingEnergyGroup && power.group!=holdingEnergyGroup){
                if(power.group || cfg.objective==SFAS_OBJECTIVE_EFFICIENCY)
                    return fail("energy_conditions_changed");
                s.clearVerified();
                s.energyReason="energy_not_verified";
                s.grade="fps_feasible";
                holdingEnergyGroup=0;
            }
            bool pass=pacing::targetsMet(s.avg,s.low,g.target,g.low);
            if (!pass)holdMiss++;
            else holdMiss = 0;
            if (holdMiss >= 2 || s.avg < g.target * .82 || s.low < g.low * .67)return fail("hold_fps_lost");
            r.put(s, true);
            clearWindow(mono());
            return true;
        }
        sfas_window w{dt.data(),dt.size(),SFAS_WIN_STEADY,power.mw,power.group,uint64_t(b.refresh_period_ns),reportMask};
        if (sfas_tuner_submit(tuner.get(), cand.ticket, &w) != SFAS_OK)return fail("tuner_rejected_window");
        feedback();
        sfas_status ts{};
        sfas_tuner_status(tuner.get(), &ts);
        s.windows = ts.windows_used;
        if (ts.state != SFAS_RUNNING) {
            if (ts.state != SFAS_FINISHED || !ts.achieved)return fail(stopName(ts.stop));
            hold = true;
            s.grade=ts.grade==SFAS_EFFICIENCY_COMPARED?"efficiency_compared":
                    ts.grade==SFAS_POWER_COMPARED?"measured_among_tested":"fps_feasible";
            s.state="hold";
            verifiedEnergy();
        }
        if(!next())return false;
        if(hold)r.event("holding",s,"verified_grade="+s.grade);
        r.put(s,true);
        return true;
    }
};
} // sf
