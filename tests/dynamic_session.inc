// Session-level replays. The same guarded ledger is used; all nodes live in a fixture directory.
struct GameSim:Sim {
    using Sim::Sim;
    bool valid=true,missing=false,migrate=false;
    uint64_t countA=0,countB=0;
    Str battery="Discharging",capacity="70",psi="some avg10=1.25 avg60=2.00 avg300=1.00 total=7412";
    adapt::Health healthNow(int temp)override{
        return adapt::checkHealth(battery,capacity,temp,level,psi,g.options.powerGuard);
    }
    bool sameGeneration()const override{return valid;}
    bool sampleTasks(adapt::Tasks &tasks)override{
        if(missing)return false;
        countA+=migrate?3:25;countB+=migrate?30:12;
        tasks={{100,{1,{countA,countB}}}};return true;
    }
};
static void play(const Str& dir,int variant){
    mode=0;focused=true;fixtureNow+=20*S;
    auto root=dir+"/freq";SysIo io(root);
    std::filesystem::create_directories(dir+"/battery");
    for(auto id:ids){
        const auto pol=root+"/policy"+std::to_string(id);
        std::filesystem::create_directories(pol);
        assert(atomic(pol+"/affected_cpus",std::to_string(id)));
        assert(atomic(io.path(id,true),"1000000\n") && atomic(io.path(id,false),"5000000\n"));
    }
    assert(atomic(dir+"/battery/temp",variant==6?"414":"320"));
    const Profile g{"com.sample.game",120,45,"power",variant==15?0u:3u};Config cfg;
    cfg.games[g.pkg]=g;cfg.mode=variant==1?"observe":"control";cfg.replay=variant==2;
    const auto raw=encode(cfg);assert(atomic(dir+"/config",raw));
    Recorder log{dir};Ledger ledger(io,dir+"/owned","01234567-aaaa-bbbb-cccc-123456789012");
    GameSim s(dir,raw,ledger.boot,g,variant!=1,cfg.replay,log,ledger,nullptr);
    anchor(s);s.meter=Meter(dir+"/battery",dir+"/missing");s.sysRoot=root;
    assert(s.prepare());assert(s.dynamicMode()==(variant!=2&&variant!=15));
    assert((s.tuner!=nullptr)==(variant==2||variant==15));
    if(variant!=2&&variant!=15)assert(s.loop.prime==1);
    bool ok=true,rescued=false,restored=false,eased=false,switched=false;
    int64_t began=0,ended=0,firstAt=0,started=mono();
    unsigned writes=0;
    for(int i=0;i<70&&ok;i++){
        sfas_frame_batch b{};strcpy(b.pkg,g.pkg.c_str());strcpy(b.layer,"game SurfaceView");b.refresh_period_ns=8333333;
        const bool menu=i<20;
        const bool pressure=i>=34&&i<43;
        b.n=menu||pressure?24:48;
        for(size_t k=0;k<b.n;++k){
            b.dt_ns[k]=pressure?(k%2?25000000:8333334):menu?16666667:8333333;
            fixtureNow+=b.dt_ns[k];
        }
        latestFrame=b.last_present_ns=mono();
        realKHz[0]=2000000;realKHz[1]=uint32_t(ledger.v[1].last.lo);
        if(variant==2&&i>=12)break;
        if(variant==7 && i>=17)s.migrate=true;
        if(variant==8 && i>=17)s.missing=true;
        if(variant==10 && i>=17)mode=10;
        if(variant==14 && i>=17)mode=6;
        if(variant==11 && i>=17)s.heat=2;
        if(variant==12 && i>=17)assert(atomic(dir+"/config",raw+"mode off\n"));
        if(variant==13 && i>=17)focused=false;
        const Pair x=ledger.v[0].last,y=ledger.v[1].last;
        if(i==8&&variant==16)assert(atomic(io.path(6,false),"4000000\n"));
        if(i==8&&variant==17){std::ofstream(io.path(6,false))<<"4000000\n";}
        if(i==8&&variant==18)++s.s.identity.generation;
        if(i==8&&variant==19)s.s.controlGate="overlay";
        if(i==8&&variant==20)s.external=true;
        if(i==17&&variant==21)s.external=true;
        if(i==17&&variant==22){
            assert(s.narrowed);b.dt_ns[2]+=50000000;
            fixtureNow+=50000000;latestFrame=b.last_present_ns=mono();
        }
        s.s.identity.at=bootNs();ok=s.step(b);
        if(!ok)break;
        writes+=(x.lo!=ledger.v[0].last.lo)+(x.hi!=ledger.v[0].last.hi)+
                (y.lo!=ledger.v[1].last.lo)+(y.hi!=ledger.v[1].last.hi);
        if(writes&&!firstAt)firstAt=mono()-started;
        if(variant==15)continue;
        if(variant==2){assert(s.s.assist.action=="replay"&&s.s.assist.changes==0);continue;}
        assert(s.s.grade=="none" && !s.hold);
        if(s.ledger.v[0].last.hi<5000000)eased=true;
        if(variant==7&&s.s.assist.main==6){switched=true;assert(s.ledger.v[0].last==s.v[0].base);}
        if(s.loop.control.inPulse()){
            if(!began)began=mono();
            rescued=true;assert(s.ledger.v[1].last.lo==3000000);
            if(variant==3)s.valid=false;
            if(variant==4)assert(atomic(io.path(6,true),"2000000\n"));
            if(variant==5)s.heat=2;
        }else if(rescued&&!restored){ended=mono();restored=true;assert(s.ledger.v[1].last.lo==1000000);}
        if(variant==1||variant==6)assert(!s.narrowed && !s.everApplied);
        if((variant==8||variant==10)&&i>=21)assert(!s.narrowed);
        if(variant==9 && i==16){s.pauseAssist();assert(s.s.assist.main==-1&&s.loop.shortFrames.empty());}
        if(i==19&&variant!=6)assert(s.s.assist.target==60&&g.target==120);
        if(i==32)assert(s.s.assist.target==120);
    }
    if(variant==0||variant==15){
        printf("same input %s: first_limit_ms=%.1f bound_changes=%u evaluated_ms=%.1f reason=%s\n",
               variant?"legacy":"dynamic",firstAt/1.e6,writes,(mono()-started)/1.e6,s.s.reason.c_str());
    }
    if(variant==15)assert(!s.s.assist.changes&&!s.s.assist.rescues&&s.s.assist.target==120);
    if(variant==16)assert(!ok&&s.s.reason=="node_identity_changed"&&!writes);
    if(variant==17)assert(s.rebased&&!rescued&&s.loop.prime==-1&&eased);
    if(variant==18)assert(!ok&&s.s.reason=="assist_evidence_lost"&&!writes);
    if(variant==19)assert(!ok&&s.s.reason=="foreground_unproven"&&!writes);
    if(variant==20||variant==21)assert(!ok&&s.s.reason=="external_policy_change"&&(variant==20?!writes:eased));
    if(variant==22)assert(ok&&s.s.fastReleases>=1&&log.journal.logs().find("fast_release")!=Str::npos);
    if(variant==0){
        const auto events=log.journal.logs();
        assert(events.find("session_begin")<events.find("control_ready")&&events.find("control_ready")<events.find("cpu_applied"));
        assert(ok&&eased&&rescued&&restored&&ended-began<=1200000000LL&&s.s.assist.changes==2);
        assert(writes<=7 && firstAt<=4500000000LL);
        const auto text=log.journal.logs();assert(text.find("\"event\":\"gear\"")!=Str::npos&&text.find("rescue policy6")!=Str::npos);
        printf("adaptive 120 -> 60 -> 120, floor restored after %.1f simulated ms, count=%u\n",(ended-began)/1.e6,s.s.assist.rescues);
    }
    if(variant==1||variant==6)assert(ok&&!rescued&&!eased);
    if(variant==2)assert(ok&&!rescued&&s.s.assist.changes==0);
    if(variant==3)assert(!ok&&rescued&&s.s.reason=="assist_evidence_lost");
    if(variant==4)assert(!ok&&rescued&&s.s.reason=="external_policy_change");
    if(variant==5||variant==11)assert(!ok&&s.s.reason=="thermal_limit");
    if(variant==7)assert(ok&&switched);
    if(variant==8||variant==10)assert(ok&&eased&&!rescued);
    if(variant==9)assert(ok&&restored);
    if(variant==12)assert(!ok&&s.s.reason=="configuration_or_lifecycle_changed");
    if(variant==13||variant==14)assert(!ok&&eased&&!rescued&&s.s.reason=="foreground_or_driver_lost");
    assert(ledger.recover());Pair a,b;
    assert(io.get(0,a)&&io.get(6,b));
    assert(a.lo==1000000&&a.hi==5000000&&b.hi==((variant==16||variant==17)?4000000:5000000)&&b.lo==(variant==4?2000000:1000000));
    printf("dynamic=%d status=%s reason=%s restored-or-yielded\n",variant,ok?"ok":"released",s.s.reason.c_str());
}
