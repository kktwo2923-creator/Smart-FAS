#include "session_cue.hpp"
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
int run() {
    int fd = lockat(home + "/owner.lock");
    if (fd < 0)return 2;
    const auto start=procStart(getpid());
    const Worker worker{std::to_string(bootNs())+"-"+std::to_string(getpid()),getpid(),start.value_or(0)};
    Recorder rec{home,worker,worker.start&&setupLive(liveDir)?liveDir:""};
    Str boot=read("/proc/sys/kernel/random/boot_id");
    SysIo io;
    Ledger ledger(io,home+"/owned",boot);
    Snap idle;
    rec.event("service_started",idle,"v0.6.0-preview6");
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
    std::unique_ptr<sfas_frames, decltype(&sfas_frames_free)> preview(sfas_frames_new(),sfas_frames_free);
    if(!fs||!preview)return 4;
    Str shownOverlay;
    IdentitySampler identities;
    sfas_foreground overlayHint{};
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
    bool needReset = true;
    while (!quit && !moduleOff()) {
        Config c;
        Str text = read(home + "/config");
        if(text!=prev){
            cooldown.clear();needReset=true;prev=text;identities.reset();rec.resetIdentity();
            Snap x;Config loaded;
            if(parseConfig(text,loaded)){
                x.state=loaded.mode;x.cue=loaded.cue?"none":"off";
                rec.event("mode_changed",x,Str("replay=")+(loaded.replay?"1":"0")+"; cue="+(loaded.cue?"1":"0"));
            }else if(!text.empty()){x.state="blocked";x.reason="config_invalid";rec.event("mode_changed",x);}
        }
        if(needReset){
            sfas_frames_reset(fs.get());sfas_frames_reset(preview.get());
            overlayHint={};shownOverlay.clear();needReset=false;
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
        sfas_foreground proof=overlayHint;
        // The hint only selects which read-only path to try; that path must
        // recheck WMS on every frame batch and never touches the ledger.
        auto st=*proof.pkg?SFAS_F_OVERLAY:sfas_frames_inspect(allow.data(),allow.size(),&proof);
        waiting.foreground(proof);waiting.cue=c.cue?"none":"off";
        if(st!=SFAS_F_OK){
            sfas_frames_reset(fs.get());
            if(st==SFAS_F_DENIED)cueBudget.foreground("");
            waiting.state="waiting";waiting.reason=sfas_frames_reason(st);
            waiting.frameStatus=st==SFAS_F_OVERLAY&&!proof.frame_readable?"modal_or_unknown_overlay":sfas_frames_reason(st);
            if(st==SFAS_F_OVERLAY && proof.frame_readable && read(home+"/config")==text){
                sfas_frame_batch sample{};sfas_foreground sampled{};
                const char *only=proof.pkg;
                const auto rc=sfas_frames_observe(preview.get(),&only,1,&sample,&sampled);
                waiting.frameStatus=sample.n?"ok":rc==SFAS_F_OVERLAY&&!sampled.frame_readable?"modal_or_unknown_overlay":sfas_frames_reason(rc);
                if(read(home+"/config")!=text||moduleOff()){
                    overlayHint={};shownOverlay.clear();sfas_frames_reset(preview.get());continue;
                }
                overlayHint=sampled.gate==SFAS_GATE_OVERLAY&&sampled.frame_readable?sampled:sfas_foreground{};
                if(rc==SFAS_F_OVERLAY&&sample.n&&sampled.gate==SFAS_GATE_OVERLAY){
                    waiting.foreground(sampled);waiting.state="observe";waiting.phase="observation";
                    waiting.avg=sample.rolling_fps;waiting.low=sample.window_n>=100?sample.low1_fps:NAN;
                    waiting.frames=sample.window_n;
                    if(shownOverlay!=waiting.pkg){
                        rec.event("observe_ready",waiting,"read_only_present; control_withheld");
                        shownOverlay=waiting.pkg;rec.put(waiting,true);
                    }
                }else if(*sampled.pkg){
                    waiting.foreground(sampled);
                    if(sampled.gate!=SFAS_GATE_OVERLAY)waiting.reason=sfas_frames_reason(rc);
                }else if(rc==SFAS_F_DENIED||rc==SFAS_F_UNKNOWN||rc==SFAS_F_IO||rc==SFAS_F_LAYER){
                    if(rc==SFAS_F_IO||rc==SFAS_F_LAYER)(void)sfas_frames_inspect(&only,1,&sampled);
                    waiting.foreground(sampled);
                    waiting.reason=sampled.gate==SFAS_GATE_OVERLAY?"foreground_overlay":sfas_frames_reason(rc);
                }
                waitEvent(waiting);pauseMs(sfas_frames_delay_ms(preview.get()));continue;
            }
            overlayHint={};shownOverlay.clear();sfas_frames_reset(preview.get());
            waitEvent(waiting);pauseMs(1500);continue;
        }
        overlayHint={};shownOverlay.clear();sfas_frames_reset(preview.get());
        const char *focus=proof.pkg;
        cueBudget.foreground(focus);
        auto blocked=cooldown.find(focus);
        if(blocked!=cooldown.end()) {
            if(mono()<blocked->second.first){
                Snap x=blocked->second.second;x.identity=waiting.identity;x.foreground(proof);x.frameStatus="not_sampled";
                rec.put(x);pauseMs(1500);continue;
            }
            cooldown.erase(blocked);
        }
        sfas_frame_batch batch{};
        st = sfas_frames_poll(fs.get(), allow.data(), allow.size(), &batch);
        if (st != SFAS_F_OK || !c.games.count(batch.pkg)) {
            waiting.state="waiting";waiting.pkg=focus;
            waiting.frameStatus=waiting.reason=sfas_frames_reason(st);
            if(st==SFAS_F_OVERLAY)waiting.controlGate="overlay";
            waitEvent(waiting);pauseMs(sfas_frames_delay_ms(fs.get()));continue;
        }
        cueBudget.foreground(batch.pkg);
        Session s(home,text,boot,c.games.at(batch.pkg),c.mode=="control",c.replay,rec,ledger,fs.get());
        s.s.identity=waiting.identity;s.s.frameStatus="ok";
        s.s.id=worker.id+"-"+std::to_string(++sequence);
        s.s.cue=!c.cue?"off":s.active?"pending":"none";
        rec.event("session_begin",s.s,"targets="+std::to_string(s.g.target)+"/"+std::to_string(s.g.low));
        waitKey.clear();
        bool ok=s.prepare();
        if(ok&&s.active&&c.cue&&!uidChecked){uidChecked=true;uiUid=systemUiUid();}
        const char*one = s.g.pkg.c_str();
        while (ok && !quit) {
            ok=s.step(batch);
            if(!ok)break;
            if(s.firstChange){
                s.firstChange=false;
                if(c.cue&&cueBudget.take(s.g.pkg,bootNs())){
                    bool resumed=false;
                    if(!sendCue(s,uiUid,batch,resumed))break;
                    if(resumed)continue;
                }else if(c.cue){
                    s.s.cue="none";
                    rec.event("cue",s.s,"duplicate_or_rate_limited");
                }
            }
            pauseMs(sfas_frames_delay_ms(fs.get()));
            if (quit)break;
            s.s.identity=identities.sample(allow,bootNs());
            st=sfas_frames_poll(fs.get(),&one,1,&batch);
            s.s.frameStatus=sfas_frames_reason(st);
            if(st!=SFAS_F_OK){
                s.fail(sfas_frames_reason(st));
                break;
            }
        }
        s.clearApplied();s.invalidateEnergy();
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
        rec.put(s.s, true);
        needReset = true;
        const int quiet=(s.s.reason=="regular_cadence_below_target" || s.s.reason=="floor_benefit_unproven" ||
            s.s.reason=="baseline_fail" || s.s.reason=="budget" || s.s.reason=="target_not_confirmed")?60:6;
        cooldown[s.g.pkg]={mono()+quiet*S,s.s};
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
int watch(const Str&pkg, int seconds) {
    if (!pkgok(pkg) || seconds < 1 || seconds > 60)return 2;
    const char*p = pkg.c_str();
    std::unique_ptr<sfas_frames, decltype(&sfas_frames_free)>f(sfas_frames_new(), sfas_frames_free);
    if (!f)return 1;
    auto until = mono() + seconds * S;
    while (!quit && mono() < until) {
        sfas_frame_batch b{};sfas_foreground fg{};
        const auto st=sfas_frames_observe(f.get(),&p,1,&b,&fg);
        if(!*fg.pkg&&(st==SFAS_F_LAYER||st==SFAS_F_IO)) (void)sfas_frames_inspect(&p,1,&fg);
        Snap s;s.foreground(fg);
        puts(("{\"status\":"+json(sfas_frames_reason(st))+",\"package\":"+json(s.pkg)+
              ",\"foreground_recognized\":"+(s.foregroundRecognized?"true":"false")+",\"control_gate\":"+json(s.controlGate)+
              ",\"new_intervals\":"+std::to_string(b.n)+",\"rolling_intervals\":"+std::to_string(b.window_n)+
              ",\"batch_fps\":"+num(b.n?b.fps:NAN)+",\"rolling_low1\":"+num(b.n&&b.window_n>=100?b.low1_fps:NAN)+
              ",\"present_ns\":"+std::to_string(b.last_present_ns)+",\"display_period_ns\":"+std::to_string(b.refresh_period_ns)+
              ",\"wrote_cpufreq\":false}").c_str());
        pauseMs(sfas_frames_delay_ms(f.get()));
    }
    return 0;
}
void usage() {
    puts("smartfas probe | identity PKG | watch PKG SECONDS | config | status | logs | set PKG AVG LOW [power|efficiency] | del PKG | mode off|observe|control | replay 0|1 | cue 0|1 | cue-check | run | recover");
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
    if(cmd=="identity"&&argc==3){
        if(!pkgok(argv[2]))return 2;
        std::vector<const char*> a{argv[2]};IdentitySampler inspect;
        const auto result=inspect.sample(a,bootNs());
        puts(("{"+result.fields(bootNs())+",\"wrote_cpufreq\":false,\"posted\":false}").c_str());
        return 0;
    }
    if (cmd == "probe" && argc == 2)return diag();
    if (cmd == "watch" && argc == 4) {
        auto sec = integer(argv[3]);
        return sec && *sec >= 1 && *sec <= 60 ? watch(argv[2], int(*sec)) : 2;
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
        bool owned=false;
        if(alive&&!moduleOff()&&x->applied&&bootNs()>=x->confirmedNs&&bootNs()-x->confirmedNs<=controlTtl){
            owned=checkOwned(home,x->applied,x->limitsTag);
            if(owned)owned=first==privateRead(path,32768)&&workerMatches(x->worker,moduleBin)&&!moduleOff();
        }
        const auto latest=liveResult(x,alive,bootNs(),owned);
        Config cfg;Str history="null";const auto cfgText=privateRead(home+"/config",32768);
        if(cfgText&&parseConfig(*cfgText,cfg))history=readLast(home,cfg);
        puts((latest.substr(0,latest.size()-1)+",\"last_game\":"+history+"}").c_str());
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
    if (cmd=="set" && (argc==5||argc==6)) {
        const Str objective=argc==6?argv[5]:"";
        if (!updateProfile(c.games,argv[2],argv[3],argv[4],argc==6?&objective:nullptr))return 2;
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
    }else if(cmd=="cue"&&argc==3){
        Str a=argv[2];if(a!="0"&&a!="1")return 2;
        c.cue=a=="1";
    }else{ 
        usage();
        return 2;
    }
    Config check;
    auto data = encode(c);
    if (!parseConfig(data, check) || !atomic(home + "/config", data)) {
        fputs("persist failed\n", stderr);
        return 1;
    }
    puts(configJson(c).c_str());
    close(lock);
    return 0;
}
