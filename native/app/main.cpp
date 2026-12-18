#include "session_cue.hpp"
#include "foreground_retry.hpp"
#include "handover.hpp"
using namespace sf;
namespace {
const Str home = "/data/adb/ktwo_smartfas";
void onSignal(int) {
    quit = 1;
}
int lockat(const Str&p, bool wait = false) {
    int fd = open(p.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd >= 0 && flock(fd, LOCK_EX | (wait ? 0 : LOCK_NB)) == 0)return fd;
    if (fd >= 0)close(fd);
    return -1;
}
void pauseMs(unsigned ms) {
    for (unsigned elapsed = 0; !quit && elapsed < ms; elapsed += 100)usleep(100000);
}
bool moduleOff() {
    return access("/data/adb/modules/ktwo_smartfas/remove", F_OK) == 0 ||
           access("/data/adb/modules/ktwo_smartfas/disable", F_OK) == 0;
}
// Only fixed package names reach cmd package. Cache resolves no game PID;
// the current window and the actual PID generation are checked separately.
struct HudPolicy {
    sfas_hud ids{}; int64_t checked=0;
    bool select(sfas_frames *fs,const AppEvidence &a,bool enable,bool diagnose=false){
        const auto now=bootNs();sfas_hud h{};h.enabled=enable;
        if((enable||diagnose) && a.confirmed(now)){
            if(!checked || now<checked || now-checked>=120*S){
                ids.sysui_uid=systemUiUid();ids.games_uid=knownPackageUid("com.oplus.games");
                ids.scene_uid=knownPackageUid("com.omarea.vtools");ids.sidebar_uid=knownPackageUid("com.coloros.smartsidebar");
                checked=bootNs();
            }
            if(a.confirmed(bootNs())){h=ids;h.enabled=enable;h.pid=a.pid;h.birth=a.generation;std::strcpy(h.pkg,a.pkg.c_str());}
        }
        sfas_frames_set_hud(fs,&h);return h.pid!=0;
    }
};
// Power, window vetoes and telemetry failures can keep the game in
// read-only tracking. This object has neither a Device nor a Ledger.
struct Discovery {
    TrackGate gate;
    adapt::Queue queue;
    adapt::Stats stats;
    bool notified=false;
    void reset(){*this=Discovery{};}
    bool identify(const AppEvidence &a,sfas_frames *fs){
        auto now=bootNs();
        if(gate.pid&&!gate.same(a,now)){reset();sfas_frames_reset(fs);}
        return gate.bind(a,now);
    }
    void collect(const Profile &g,const AppEvidence &a,const sfas_foreground &proof,
                 const sfas_frame_batch &b,sfas_fstatus st,Snap &out){
        const bool game=gate.same(a,bootNs())&&a.pkg==g.pkg&&g.pkg==proof.pkg&&
            procStart(a.pid)==a.generation;
        const bool readable=game&&proof.frame_readable&&
            (proof.gate==SFAS_GATE_CLEAR||proof.gate==SFAS_GATE_OVERLAY)&&
            (st==SFAS_F_OK||st==SFAS_F_OVERLAY||st==SFAS_F_WARMUP);
        if(!readable){
            if(queue.q||queue.attempted)queue=adapt::Queue{};
            stats={};gate.gap();
            if(!game)gate.reset("identity_lost");
            out.tracking=gate;return;
        }
        stats.requested=stats.target=g.target;stats.features=g.features;stats.options=g.options;
        stats.action=(g.features&Dynamic)?"observe":"off";
        if((g.features&QueueFrames)!=0){
            queue.poll(a,g.pkg,b,stats);
            gate.submit(queue.latest,mono());
        }
        // An empty warm-up batch can start read-only submission telemetry.
        // No part of it is carried across the first good presentation fence.
        if(!b.n)gate.gap();else gate.presentation(b,proof,mono());
        out.tracking=gate;out.assist=stats;
    }
};
int run() {
    if(!diskCurrent(moduleBin))return 2;
    int fd = lockat(home + "/owner.lock");
    if (fd < 0)return 2;
    const auto start=procStart(getpid());
    const Worker worker{std::to_string(bootNs())+"-"+std::to_string(getpid()),getpid(),start.value_or(0)};
    Recorder rec{home,worker,worker.start&&setupLive(liveDir)?liveDir:""};
    Str boot=read("/proc/sys/kernel/random/boot_id");
    SysIo io;
    Ledger ledger(io,home+"/owned",boot);
    Snap idle;
    rec.event("service_started",idle,"v0.11.0-preview11");
    const bool hasJournal=access(ledger.path.c_str(),F_OK)==0;
    if(!ledger.recover()){
        idle.state="blocked";idle.reason=ledger.error;
        rec.event("recovery",idle,"unconfirmed");
        rec.event("service_stopped",idle);
        rec.put(idle,true);
        return 3;
    }
    if(hasJournal)rec.event("recovery",idle,"completed_or_old_record_discarded");
    std::unique_ptr<sfas_frames, decltype(&sfas_frames_free)> fs(sfas_frames_new(), sfas_frames_free);
    if(!fs)return 4;
    Str shownOverlay;
    IdentitySampler identities;HudPolicy hud;Discovery discovery;
    Str prev="!initial!";
    Str waitKey;
    int64_t lastWait=0;
    unsigned sequence=0,uiUid=0;
    bool uidChecked=false;
    CueBudget cueBudget;
    auto waitEvent=[&](const Snap &x){
        const auto now=bootNs();const bool game=!x.pkg.empty()||x.identity.confirmed(now);
        const Str key=game?x.pkg+" "+x.reason:"outside_game";
        const auto gap=game?5000000000LL:30000000000LL;
        if(key!=waitKey && (!lastWait||now-lastWait>=gap|| (game&&waitKey=="outside_game"))){
            rec.event("waiting",x);waitKey=key;lastWait=now;
        }
        rec.put(x);
    };
    std::map<Str,std::pair<int64_t,Snap>> cooldown;
    bool needReset = true,inspectHud=false;
    while (!quit && !moduleOff() && diskCurrent(moduleBin)) {
        Config c;
        Str text = read(home + "/config");
        if(text!=prev){
            cooldown.clear();needReset=true;inspectHud=false;prev=text;identities.reset();rec.resetIdentity();
            Snap x;Config loaded;
            if(parseConfig(text,loaded)){
                x.state=loaded.mode;x.cue=loaded.cue?"none":"off";
                rec.event("mode_changed",x,Str("replay=")+(loaded.replay?"1":"0")+"; cue="+(loaded.cue?"1":"0"));
            }else if(!text.empty()){x.state="blocked";x.reason="config_invalid";rec.event("mode_changed",x);}
        }
        if(needReset){
            sfas_frames_reset(fs.get());discovery.reset();shownOverlay.clear();needReset=false;
        }
        Snap waiting;
        const bool valid = parseConfig(text, c);
        if (!valid || c.mode == "off" || c.games.empty()) {
            const bool missing = text.empty() && access((home + "/config").c_str(), F_OK) != 0;
            waiting.state = valid || missing ? "off" : "blocked";
            waiting.reason = valid || missing ? "no_active_profile" : "config_invalid";
            cueBudget.foreground("");
            waiting.cue=c.cue?"none":"off";
            waitEvent(waiting);
            pauseMs(1700);
            continue;
        }
        std::vector<const char*> allow;
        for(auto &[p,g]:c.games)allow.push_back(p.c_str());
        waiting.identity=identities.sample(allow,bootNs());
        if(!discovery.identify(waiting.identity,fs.get())){
            waiting.state="waiting";waiting.reason=waiting.identity.state=="not_target"?"not_allowlisted":"foreground_unproven";
            cueBudget.foreground("");waitEvent(waiting);pauseMs(600);continue;
        }
        waiting.tracking=discovery.gate;
        // One exact focus owner per sample; do not let another listed game
        // inherit the first game's frame anchor while the PID cache is warm.
        const char *subject=waiting.identity.pkg.c_str();
        hud.select(fs.get(),waiting.identity,c.hud,inspectHud);
        // A single collector owns the acquisition anchor. An overlay batch
        // cannot enter a Session, and leaving that scope starts a new anchor.
        std::vector<const char*> defer;
        const auto now=mono();
        for(auto i=cooldown.begin();i!=cooldown.end();){
            if(now>=i->second.first)i=cooldown.erase(i);
            else{defer.push_back(i->first.c_str());++i;}
        }
        sfas_foreground proof{};sfas_frame_batch batch{};
        auto st=sfas_frames_acquire(fs.get(),&subject,1,defer.data(),defer.size(),&batch,&proof);
        if(quit||moduleOff()||!diskCurrent(moduleBin)||read(home+"/config")!=text){needReset=true;continue;}
        waiting.foreground(proof);waiting.cue=c.cue?"none":"off";
        if(st==SFAS_F_DENIED)cueBudget.foreground("");
        if(proof.gate==SFAS_GATE_CLEAR)cueBudget.foreground(proof.pkg);
        const bool overlay=proof.gate==SFAS_GATE_OVERLAY;
        if(overlay&&proof.frame_readable)inspectHud=true;
        if(st==SFAS_F_DENIED||st==SFAS_F_UNKNOWN)identities.reset();
        waiting.hudEnabled=c.hud;
        if(c.mode=="observe")waiting.controlWait="observe";
        if(!overlay||!proof.frame_readable)shownOverlay.clear();
        discovery.collect(c.games.at(waiting.identity.pkg),waiting.identity,proof,batch,st,waiting);
        if(discovery.gate.state==TrackState::tracking&&!discovery.notified){
            waiting.state="observe";waiting.phase="observation";
            rec.event("tracking",waiting,"read_only; source="+discovery.gate.reason);
            discovery.notified=true;
        }
        if(st==SFAS_F_DEFERRED){
            const auto blocked=cooldown.find(proof.pkg);
            if(blocked!=cooldown.end()){
                Snap x=blocked->second.second;x.identity=waiting.identity;x.tracking=waiting.tracking;x.foreground(proof);x.frameStatus="not_sampled";
                rec.put(x);pauseMs(1500);continue;
            }
        }
        if(st==SFAS_F_OK&&c.mode=="control"&&competingWriter()){
            // Do not drop the tracking anchor while another service is
            // handing the game over. Do not acquire, release or change a cap.
            waiting.state="observe";waiting.phase="observation";
            waiting.reason="external_policy_change";waiting.controlWait="external";
            waiting.frameStatus="ok";waiting.avg=batch.rolling_fps;
            waiting.low=batch.window_n>=100?batch.low1_fps:NAN;waiting.frames=batch.window_n;
            waitEvent(waiting);pauseMs(200);continue;
        }
        if(st!=SFAS_F_OK||!c.games.count(batch.pkg)){
            waiting.state="waiting";waiting.reason=overlay?"foreground_overlay":sfas_frames_reason(st);
            waiting.frameStatus=overlay&&!proof.frame_readable?"modal_or_unknown_overlay":batch.n?"ok":sfas_frames_reason(st);
            if(st==SFAS_F_OVERLAY&&overlay&&batch.n){
                waiting.state="observe";waiting.phase="observation";
                waiting.avg=batch.rolling_fps;waiting.low=batch.window_n>=100?batch.low1_fps:NAN;
                waiting.frames=batch.window_n;
                if(shownOverlay!=waiting.pkg){
                    rec.event("observe_ready",waiting,"read_only_present; control_withheld");
                    shownOverlay=waiting.pkg;rec.put(waiting,true);
                }
            }
            waitEvent(waiting);
            pauseMs(proof.frame_readable?sfas_frames_delay_ms(fs.get()):1500);
            continue;
        }
        cueBudget.foreground(batch.pkg);
        if(!discovery.gate.presentFresh||!discovery.gate.clear||!discovery.gate.same(waiting.identity,bootNs())){
            needReset=true;waiting.state="waiting";waiting.reason="assist_evidence_lost";waiting.controlWait="no_evidence";
            waitEvent(waiting);pauseMs(200);continue;
        }
        Session s(home,text,boot,c.games.at(batch.pkg),c.mode=="control",c.replay,rec,ledger,fs.get());
        s.s.identity=waiting.identity;s.s.frameStatus="ok";s.s.foreground(proof);
        s.s.tracking=discovery.gate;
        // Transfer the same scoped descriptor, not a second attachment.
        if(s.g.features&QueueFrames){
            s.loop.queue=std::move(discovery.queue);s.s.assist.queue=discovery.stats.queue;
            s.s.assist.submit=discovery.stats.submit;s.s.assist.match=discovery.stats.match;
        }
        discovery.reset();
        if(proof.hud_passed && (!c.hud||!waiting.identity.confirmed(bootNs())||waiting.identity.pkg!=batch.pkg)){
            needReset=true;waiting.state="waiting";waiting.reason="assist_evidence_lost";waiting.controlWait="no_evidence";
            waitEvent(waiting);pauseMs(200);continue;
        }
        s.s.id=worker.id+"-"+std::to_string(++sequence);
        s.s.cue=!c.cue?"off":s.active?"pending":"none";
        rec.event("session_begin",s.s,"targets="+std::to_string(s.g.target)+"/"+std::to_string(s.g.low)+"; hud="+s.s.hudReason+"; layers="+std::to_string(s.s.hudLayers));
        waitKey.clear();
        bool ok=s.prepare();
        if(ok&&s.active&&c.cue&&!uidChecked){uidChecked=true;uiUid=systemUiUid();}
        sfas_session_poll endProof{SFAS_F_UNKNOWN,0};
        while (ok && !quit) {
            ok=s.step(batch);
            if(!ok)break;
            if(s.firstChange){
                s.firstChange=false;
                // Never relax the separate SystemUI Toast gate or end a
                // verified HUD session just to display a transient notification.
                if(c.cue && s.s.hudPassed){s.s.cue="none";rec.event("cue",s.s,"skipped_under_hud");}
                else if(c.cue&&cueBudget.take(s.g.pkg,bootNs())){
                    s.pauseAssist();
                    bool resumed=false;
                    if(!sendCue(s,uiUid,batch,resumed))break;
                    if(resumed){
                        if(s.g.features){
                            identities.reset();
                            s.s.identity=identities.sample(allow,bootNs());
                        }
                        continue;
                    }
                }else if(c.cue){
                    s.s.cue="none";
                    rec.event("cue",s.s,"duplicate_or_rate_limited");
                }
            }
            if(s.loop.control.inPulse()){
                const auto left=s.loop.control.until-mono();
                if(left>0)usleep(useconds_t(std::min<int64_t>(left/1000,65000)));
                if(!quit && mono()>=s.loop.control.until && !s.unwindDynamic(true))break;
            }else pauseMs(sfas_frames_delay_ms(fs.get()));
            if (quit)break;
            s.s.identity=identities.sample(allow,bootNs());
            const auto poll=sfas_frames_poll_session(fs.get(),s.g.pkg.c_str(),&batch);
            st=poll.status;
            if(st==SFAS_F_OK){
                sfas_foreground current{};sfas_frames_last_guard(fs.get(),&current);
                if((!s.s.identity.confirmed(bootNs())||s.s.identity.pkg!=s.g.pkg ||
                   s.s.identity.pid!=waiting.identity.pid || s.s.identity.generation!=waiting.identity.generation)){
                    s.fail("assist_evidence_lost");break;
                }
                s.s.foreground(current);
            }
            s.s.frameStatus=sfas_frames_reason(st);
            if(st!=SFAS_F_OK){
                endProof=poll;
                s.fail(sfas_frames_reason(st));
                break;
            }
        }
        s.finishReview(false);
        s.loop.queue.close(s.s.assist,"off");s.s.assist={};
        s.clearApplied();s.invalidateEnergy();s.s.tracking.reset("released");
        s.s.state="released";s.s.limits="[]";s.s.grade="none";
        if(s.s.reason.empty())s.s.reason=quit?"stopped":"session_ended";
        rec.put(s.s,true);
        const bool had=access(ledger.path.c_str(),F_OK)==0;
        if(!ledger.recover()){
            s.s.state="blocked";s.s.reason=ledger.error;
            rec.event("recovery",s.s,"unconfirmed");rec.event("session_end",s.s);
            rec.event("service_stopped",s.s);rec.put(s.s,true);
            return 3;
        }
        if(had)rec.event("recovery",s.s,"released_own_bounds_or_yielded_to_external");
        rec.event("session_end",s.s,s.everApplied?"had_verified_change":"no_applied_change");
        sfas_freq_close(s.d.m);
        s.d.m = nullptr;
        s.s.ebpf = false;
        s.s.reports = "[]";
        s.s.state = "released";
        s.s.grade="none";
        if (s.s.reason.empty())s.s.reason = quit ? "stopped" : "session_ended";
        s.s.limits = "[]";
        // A missing layer has no exit proof. Ask WMS only after restoring
        // ownership so a stalled diagnostic never delays releasing bounds.
        const bool leftAfterMissingLayer=!quit&&endProof.status==SFAS_F_LAYER&&sfas_frames_confirm_exit(s.g.pkg.c_str());
        const auto quiet=foregroundRetryNs(s.s.reason,endProof,leftAfterMissingLayer);
        if(!quiet){
            cueBudget.foreground("");
            identities.reset();rec.resetIdentity();
            s.s.identity={};s.s.foregroundRecognized=false;s.s.controlGate="unconfirmed";
        }
        rec.put(s.s, true);
        needReset = true;
        if(quiet)cooldown[s.g.pkg]={mono()+quiet,s.s};
    }
    rec.resetIdentity();idle.state="stopped";idle.reason="session_closed";
    rec.event("service_stopped",idle);
    rec.put(idle,true);
    close(fd);
    return 0;
}
int cueCheck(const Str &dex) {
    CueJob job;
    if(!job.launch(true,dex)){puts("{\"ready\":false,\"detail\":\"cue_launch_failed\",\"posted\":false}");return 2;}
    const int64_t until=bootNs()+2500000000LL;
    while(bootNs()<until&&!job.pollExit())usleep(25000);
    const bool ready=job.done&&job.code==0&&job.text.rfind("OK ready sdk=",0)==0;
    const auto uid=ready?systemUiUid():0u;
    puts((Str("{\"ready\":")+(ready&&uid?"true":"false")+",\"systemui_uid\":"+std::to_string(uid)+
        ",\"posted\":false,\"detail\":"+json(plain(job.text,180))+"}").c_str());
    return ready&&uid?0:1;
}
int watch(const Str&pkg, int seconds,bool tryHud) {
    if (!pkgok(pkg) || seconds < 1 || seconds > 60)return 2;
    const char*p = pkg.c_str();
    std::unique_ptr<sfas_frames, decltype(&sfas_frames_free)>f(sfas_frames_new(), sfas_frames_free);
    if (!f)return 1;
    IdentitySampler who;HudPolicy hud;TrackGate observed;std::vector<const char*> games{p};
    auto until = mono() + seconds * S;
    while (!quit && mono() < until) {
        sfas_frame_batch b{};sfas_foreground fg{};
        const AppEvidence identity=who.sample(games,bootNs());
        if(observed.pid&&!observed.same(identity,bootNs()))sfas_frames_reset(f.get());
        const bool identified=observed.bind(identity,bootNs());
        if(tryHud)hud.select(f.get(),identity,true);
        const auto st=sfas_frames_observe(f.get(),&p,1,&b,&fg);
        if(!*fg.pkg&&(st==SFAS_F_LAYER||st==SFAS_F_IO)) (void)sfas_frames_inspect(&p,1,&fg);
        Snap s;s.foreground(fg);s.identity=identity;
        if(identified && b.n && observed.same(identity,bootNs())&&procStart(identity.pid)==identity.generation)
            observed.presentation(b,fg,mono());
        else observed.gap();
        s.tracking=observed;
        puts(("{\"status\":"+json(sfas_frames_reason(st))+",\"package\":"+json(s.pkg)+
              ",\"foreground_recognized\":"+(s.foregroundRecognized?"true":"false")+",\"control_gate\":"+json(s.controlGate)+
              s.hudFields()+s.trackingFields()+",\"new_intervals\":"+std::to_string(b.n)+",\"rolling_intervals\":"+std::to_string(b.window_n)+
              ",\"batch_fps\":"+num(b.n?b.fps:NAN)+",\"rolling_low1\":"+num(b.n&&b.window_n>=100?b.low1_fps:NAN)+
              ",\"present_ns\":"+std::to_string(b.last_present_ns)+",\"display_period_ns\":"+std::to_string(b.refresh_period_ns)+
              ",\"wrote_cpufreq\":false}").c_str());
        pauseMs(sfas_frames_delay_ms(f.get()));
    }
    return 0;
}
void usage() {
    puts("smartfas probe | identity PKG | watch PKG SECONDS | config | status | logs | set PKG AVG LOW [power|efficiency [0|1|3|4|5|7 [AUTO_LOW MARGIN_X10 TRIM_PM safe|balanced|sport POWER_GUARD]]] | del PKG | mode off|observe|control | replay 0|1 | cue 0|1 | hud 0|1 | watch-hud PKG SECONDS | cue-check | handover | run | recover");
}
}
int main(int argc, char**argv) {
    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);
    umask(0077);
    if (argc < 2) {
        usage();
        return 2;
    }
    Str cmd = argv[1];
    if(cmd=="--version"&&argc==2){puts("Smart FAS 0.11.0-preview11");return 0;}
    if(cmd=="identity"&&argc==3){
        if(!pkgok(argv[2]))return 2;
        std::vector<const char*> a{argv[2]};IdentitySampler inspect;
        const auto result=inspect.sample(a,bootNs());
        puts(("{"+result.fields(bootNs())+",\"wrote_cpufreq\":false,\"posted\":false}").c_str());
        return 0;
    }
    if (cmd == "probe" && argc == 2)return diag();
    if ((cmd == "watch"||cmd=="watch-hud") && argc == 4) {
        auto sec = integer(argv[3]);
        return sec && *sec >= 1 && *sec <= 60 ? watch(argv[2], int(*sec),cmd=="watch-hud") : 2;
    }
    if (cmd == "help" || cmd == "--help") {
        usage();
        return 0;
    }
    if (geteuid() != 0) {
        fputs("root manager required\n", stderr);
        return 1;
    }
    if(cmd=="cue-check"&&argc==2){
        const Str exe=argv[0];const auto slash=exe.rfind('/');
        return cueCheck(slash!=Str::npos?exe.substr(0,slash)+"/fas-toast.dex":toastDex);
    }
    if(cmd=="logs"&&argc==2){
        struct stat owner{};
        const bool safe=!lstat(home.c_str(),&owner)&&S_ISDIR(owner.st_mode)&&owner.st_uid==0&&!(owner.st_mode&0077);
        puts(safe?Journal(home).logs().c_str():"{\"available\":false,\"events\":[]}");
        return 0;
    }
    if (cmd!="status"&&mkdir(home.c_str(),0700)&&errno!=EEXIST) {
        perror("data directory");
        return 1;
    }
    struct stat st {};
    if(cmd!="status"&&(lstat(home.c_str(),&st)||!S_ISDIR(st.st_mode)||st.st_uid!=0||(st.st_mode&0077))) {
        fputs("private state directory required\n", stderr);
        return 1;
    }
    if(cmd=="handover"&&argc==2)return handover(home,moduleBin,Str(liveDir)+"/state");
    if (cmd == "run" && argc == 2)return run();
    if (cmd == "recover" && argc == 2) {
        int fd = lockat(home + "/owner.lock");
        if (fd < 0) {
            fputs("worker owns lock\n", stderr);
            return 2;
        }
        SysIo io;
        Ledger ledger(io, home + "/owned", read("/proc/sys/kernel/random/boot_id"));
        bool ok = ledger.recover();
        if (!ok)fprintf(stderr, "%s\n", ledger.error.c_str());
        close(fd);
        return ok ? 0 : 3;
    }
    if(cmd=="status"&&argc==2){
        const Str path=Str(liveDir)+"/state";
        auto first=privateRead(path,32768);
        auto x=first?parseLive(*first):std::optional<Live>{};
        const bool alive=x&&workerMatches(x->worker,moduleBin);
        const bool outdated=x&&!alive&&obsolete(x->worker,moduleBin,home+"/owner.lock");
        bool owned=false;
        if(alive&&!moduleOff()&&x->applied&&bootNs()>=x->confirmedNs&&bootNs()-x->confirmedNs<=controlTtl){
            owned=checkOwned(home,x->applied,x->limitsTag);
            if(owned)owned=first==privateRead(path,32768)&&workerMatches(x->worker,moduleBin)&&!moduleOff();
        }
        const auto latest=liveResult(x,alive,bootNs(),owned);
        Config cfg;Str history="null";const auto cfgText=privateRead(home+"/config",32768);
        if(cfgText&&parseConfig(*cfgText,cfg))history=readLast(home,cfg);
        puts((latest.substr(0,latest.size()-1)+",\"worker_image\":"+json(outdated?"replaced":alive?"current":"unknown")+
              ",\"worker_pid\":"+(alive||outdated?std::to_string(x->worker.pid):"null")+",\"last_game\":"+history+"}").c_str());
        return 0;
    }
    int lock = lockat(home + "/config.lock", true);
    if (lock < 0)return 2;
    Config c;
    Str raw = read(home + "/config");
    if ((!raw.empty() || access((home + "/config").c_str(), F_OK) == 0) && !parseConfig(raw, c)) {
        fputs("invalid config; no write\n", stderr);
        return 2;
    }
    if (cmd == "config" && argc == 2) {
        puts(configJson(c).c_str());
        return 0;
    }
    if (cmd=="set" && ((argc>=5 && argc<=7)||argc==12)) {
        const Str objective=argc>=6?argv[5]:"",mask=argc>=7?argv[6]:"";
        if (!updateProfile(c.games,argv[2],argv[3],argv[4],argc>=6?&objective:nullptr,argc>=7?&mask:nullptr))return 2;
        if(argc==12 && !parseOptions(argv[7],argv[8],argv[9],argv[10],argv[11],c.games.at(argv[2]).options))return 2;
    } else if (cmd == "del" && argc == 3) {
        if (!c.games.erase(argv[2]))return 2;
        if (c.games.empty())c.mode = "off";
    } else if (cmd == "mode" && argc == 3) {
        Str m = argv[2];
        if ((m != "off" && m != "observe" && m != "control") || (m != "off" && c.games.empty()))return 2;
        c.mode = m;
    } else if (cmd == "replay" && argc == 3) {
        Str a = argv[2];
        if (a != "0" && a != "1")return 2;
        c.replay=a=="1";
    }else if(cmd=="hud"&&argc==3){
        const Str a=argv[2];if(a!="0"&&a!="1")return 2;c.hud=a=="1";
    }else if(cmd=="cue"&&argc==3){
        Str a=argv[2];if(a!="0"&&a!="1")return 2;
        c.cue=a=="1";
    }else{ 
        usage();
        return 2;
    }
    Config check;
    auto data = encode(c);
    if (!parseConfig(data, check) || encode(check)!=data || !atomic(home + "/config", data) || read(home+"/config")!=trim(data)) {
        fputs("persist failed\n", stderr);
        return 1;
    }
    puts(configJson(c).c_str());
    close(lock);
    return 0;
}
