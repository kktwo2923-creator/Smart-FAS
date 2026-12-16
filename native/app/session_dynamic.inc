    // Included once inside Session. Dynamic control never shares a measurement
    // window with an OPP search, paired trial or replay energy comparison.
    bool dynamicMode()const{return (g.features&Dynamic)&&!replay;}
    virtual bool sameGeneration()const{
        return loop.pid && s.identity.confirmed(bootNs()) && s.identity.pkg==g.pkg &&
            s.identity.pid==loop.pid && s.identity.generation==loop.generation &&
            procStart(pid_t(loop.pid))==loop.generation;
    }
    virtual bool sampleTasks(adapt::Tasks& out){return adapt::Residency::scan(loop.pid,loop.generation,v,out);}
    void pauseAssist(){
        if(!g.features)return;
        loop.breakWindow();loop.residency={};loop.leader.clear();loop.proofAt=loop.lastScan=0;
        s.assist.pid=s.assist.share=NAN;s.assist.main=-1;
        if(g.features&QueueFrames){
            if(loop.queue.q)loop.queue.attempted=false;
            loop.queue.close(s.assist,"waiting");
        }
    }
    // Return to the exact original pair after a CPCS switch or loss. An
    // unverified state never authorizes even a corrective fresh policy write:
    // fail() routes it through normal ownership-aware outer recovery instead.
    bool dynamicApply(int axis,const Pair &to,const Str &op){
        if(!active||replay||!armed||!dynamicMode()||axis<0||size_t(axis)>=v.size())return fail("adaptive_unavailable");
        if(to==ledger.v[axis].last)return true;
        const auto &dom=v[axis];
        const bool returning=to==dom.base;
        if(!returning){
            const auto valid=[&](int64_t x){return std::binary_search(dom.opp.begin(),dom.opp.end(),x);};
            if((to.lo!=dom.base.lo&&!valid(to.lo))||(to.hi!=dom.base.hi&&!valid(to.hi)))return fail("candidate_invalid");
        }
        if(!enabled()||!platform())return fail(s.reason.empty()?"state_changed":s.reason);
        // Expiry only relinquishes our own minimum. Never wait on two dumpsys
        // calls (or delay restoration) before reverting a transient lift.
        const bool dropFloor=returning && op=="recover" && ledger.v[axis].last.hi==to.hi && ledger.v[axis].last.lo>to.lo;
        if(!dropFloor){
            if(!thermal(true))return false;
            if(!guard()||!driver(clock0))return fail("foreground_or_driver_lost");
            if(!sameGeneration()||!enabled())return fail("assist_evidence_lost");
        }
        if(!returning){
            const auto fresh=meter.sample();const auto now=mono();
            if(level!=0||fresh.temp<0||fresh.temp>=410||baseTemp<0||std::abs(baseTemp-fresh.temp)>25||
               !loop.proofAt||now<loop.proofAt||now-loop.proofAt>950*adapt::ms ||
               now<loop.last||now-loop.last>700*adapt::ms||!adapt::reportFor(d,dom,ledger.v[axis].last,now))
                return fail("assist_evidence_lost");
        }
        std::vector<Pair> all;
        for(const auto &p:ledger.v)all.push_back(p.last);
        all[axis]=to;
        // No second writer: both modes pass through Ledger, with the same
        // original boot snapshot, readback and external-owner rules.
        s.assist.action=op;
        const auto before=ledger.v[axis].last;
        if(!commitLimits(all,op!="rescue"))return false;
        if(op=="rescue"){
            loop.control.until=mono()+550*adapt::ms;
            s.assist.rescues=loop.control.rescues;
        }
        r.event("assist",s,op+" policy"+std::to_string(dom.id)+" "+std::to_string(before.lo)+".."+
            std::to_string(before.hi)+" -> "+std::to_string(to.lo)+".."+std::to_string(to.hi)+" kHz");
        return true;
    }
    bool unwindDynamic(){
        if(loop.control.inPulse()){
            loop.control.restore(mono());loop.breakWindow();
        }
        for(size_t i=0;i<v.size();i++)if(ledger.v[i].last!=v[i].base)
            if(!dynamicApply(int(i),v[i].base,"recover"))return false;
        return true;
    }
    void sampleLeader(int64_t now){
        if(loop.lastScan && now-loop.lastScan<500*adapt::ms)return;
        loop.lastScan=now;
        adapt::Tasks tasks;
        auto &a=s.assist;
        if(sampleTasks(tasks)){
            auto diff=loop.residency.feed(std::move(tasks),v.size(),now,sysconf(_SC_CLK_TCK));
            loop.leader.feed(diff);
        }else{loop.residency={};loop.leader.clear();}
        const int j=loop.leader.index;
        loop.proofAt=j>=0?now:0;
        a.main=j>=0?int(v[j].id):-1;
        a.share=j>=0?100.*loop.leader.share[j]:NAN;
    }
    bool dynamicStep(const sfas_frame_batch &b,int temp){
        auto &a=s.assist;
        const auto now=mono();
        auto &c=loop.control;
        if(!loop.pid && s.identity.pkg==g.pkg && s.identity.confirmed(bootNs())){
            loop.pid=s.identity.pid;loop.generation=s.identity.generation;
        }
        if(!sameGeneration()){
            if(narrowed || (loop.pid&&s.identity.confirmed(bootNs())))return fail("assist_evidence_lost");
            loop.residency={};loop.leader.clear();loop.proofAt=0;loop.breakWindow();
            a.pid=a.share=NAN;a.main=-1;a.action="waiting";return true;
        }
        const bool cool=level==0 && temp>=0 && temp<410;
        if(c.inPulse() && (now>=c.until||!cool)){
            auto back=c.restore(now);
            if(!dynamicApply(back.index,back.pair,back.action))return false;
            loop.breakWindow();return true;
        }
        const int prior=loop.leader.index;
        sampleLeader(now);
        const int j=loop.leader.index;
        if(prior!=j)c.resetVotes();
        if(narrowed && (prior!=j || !cool || !loop.proofAt || now-loop.proofAt>950*adapt::ms)){
            loop.breakWindow();return unwindDynamic();
        }
        const auto pulse=loop.take(b,after);
        if(!pulse)return true;
        const auto &p=*pulse;
        if(!p.seconds){a.action="waiting";a.pid=NAN;loop.breakWindow();return !narrowed||unwindDynamic();}
        if((g.features&AutoGear) && loop.gear.update(p,now,!narrowed&&cool)){
            if(narrowed && !unwindDynamic())return false;
            a.target=loop.gear.target;a.changes=loop.gear.changes;
            r.event("gear",s,"requested="+std::to_string(g.target)+"; effective="+std::to_string(a.target));
            loop.breakWindow();a.pid=NAN;a.action=active?"learning":"observe";
            s.avg=s.low=s.medianMs=s.latePct=NAN;s.frames=0;
            s.pacingKind="unknown";s.quarters=-1;invalidateEnergy();clearWindow(mono());return true;
        }
        if(j<0 || !loop.proofAt || now-loop.proofAt>950*adapt::ms || !cool){
            a.action=active?"waiting":"observe";a.pid=NAN;c.resetVotes();return !narrowed||unwindDynamic();
        }
        std::vector<Pair> limits;
        for(const auto &x:ledger.v)limits.push_back(x.last);
        const auto khz=adapt::reportFor(d,v[j],limits[j],mono());
        if(!khz && narrowed){c.resetVotes();a.pid=NAN;return unwindDynamic();}
        const int q=loop.prime;
        double primeShare=q>=0?loop.leader.share[q]:0.;
        if(q>=0 && q!=j && !adapt::reportFor(d,v[q],limits[q],mono()))primeShare=0;
        // If one of our own caps may be limiting a faster gear, release it
        // before asking for evidence of that gear or raising any floor.
        if(narrowed && !c.inPulse() && (g.features&AutoGear) && a.target<g.target && p.fps>a.target*1.10){
            c.resetVotes();return unwindDynamic();
        }
        auto pick=c.decide(p,a.target,g.low,j,q,primeShare,khz,khz!=0,now,v,limits);
        a.pid=c.pid.seeded?c.pid.output:NAN;
        if(!active){
            if(c.inPulse())c.restore(now);
            a.action="observe";return true;
        }
        a.action=pick.action;
        if(pick.index<0)return true;
        if(pick.action=="rescue" && narrowed){c.restore(now);return unwindDynamic();}
        return dynamicApply(pick.index,pick.pair,pick.action);
    }
