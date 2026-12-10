#include "sfas_tuner.h"
#include "pacing.hpp"
#include "energy.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <vector>
namespace {
using Key = std::array<uint16_t, SFAS_MAX_POLICIES * 2>;
constexpr unsigned M = SFAS_MAX_POLICIES;
struct Stat {
    Key k{};
    bool ok = true, mixed = false;
    unsigned n = 0;
    double fps = INFINITY, low = INFINITY, minp = INFINITY, maxp = 0;
    uint64_t group = 0;
    sfas_energy::Totals total;
    std::array<sfas_energy::Totals,2> passes{};
    void add(bool pass, const sfas_metrics &m, const sfas_window &w) {
        ok &= pass;
        ++n;
        fps = std::min(fps,m.avg_fps);
        low = std::min(low,m.low1_fps);
        if (!w.power_group || (group && group != w.power_group) ||
            !total.addMean(w.power_mw,m.duration_ns,m.frames)) {
            mixed = true;
            return;
        }
        group = w.power_group;
        minp = std::min(minp,w.power_mw);
        maxp = std::max(maxp,w.power_mw);
    }
    void confirm(const Stat &reverse) {
        passes = {total,reverse.total};
        mixed |= reverse.mixed || group != reverse.group;
        if (!mixed && !total.merge(reverse.total)) mixed = true;
        n += reverse.n;
        fps = std::min(fps,reverse.fps);
        low = std::min(low,reverse.low);
        minp = std::min(minp,reverse.minp);
        maxp = std::max(maxp,reverse.maxp);
    }
    double power() const {return !mixed && group ? total.mw() : NAN;}
};
struct Domain {
    std::vector<uint32_t> k;
    uint16_t lo, hi;
};
}
struct sfas_tuner {
    sfas_config c{};
    std::vector<Domain>d;
    Key base{}, pos{}, cur{}, anchor{}, frontier{};
    sfas_phase phase = SFAS_BASELINE;
    sfas_state state = SFAS_RUNNING;
    sfas_grade grade = SFAS_NO_RESULT;
    sfas_stop stop = SFAS_STOP_NONE;
    uint64_t ticket = 1;
    uint32_t used = 0, bad = 0, repeats = 0;
    unsigned axis = 0, turn = 0, up = 0, floorStep = 0;
    struct Point {double fps=0, low=0;};
    struct PairTrial {bool active=false; unsigned axis=0; Key a{}, b{}; Point a1{},b1{},a2{};} pair;
    Point baseFailure{};
    std::array<bool,SFAS_MAX_POLICIES> rescueTried{};
    sfas_feedback fb{SFAS_RESPONSE_NONE,-1,0,0,0,0,0};
    pacing::Report pacing{};
    uint64_t lastPeriod=0;
    unsigned cadenceRun=0;
    sfas_phase resumePhase=SFAS_BASELINE;
    bool rechecked=false, driverWitness=false;
    std::vector<Stat> firstVerify;
    bool alt = false, raised = false, second = false, hasWinner = false;
    std::vector<Stat> pool, finals;
    Stat winner{}, seq{};
    std::vector<Key> shortlist;
    size_t verifyIdx = 0;
    void emit(sfas_phase ph, const Key&k) {
        phase = ph;
        cur = k;
        ticket++;
        seq = Stat{};
        seq.k = k;
        if (ph != SFAS_RECHECK) rechecked = false;
    }
    void exit(sfas_state st, sfas_stop why) {
        if(pair.active){pair.active=false;if(fb.response==SFAS_RESPONSE_TESTING){fb.response=SFAS_RESPONSE_INTERRUPTED;++fb.inconclusive;}}
        state = st;
        stop = why;
        emit(SFAS_RESTORE, base);
    }
    double freqScore(const Key&k)const {
        double z = 0;
        for (unsigned i = 0; i < d.size(); i++) {
            double denom = d[i].k[d[i].hi];
            z += (d[i].k[k[M + i]] + 0.25 * d[i].k[k[i]]) / denom;
        }
        return z;
    }
    uint64_t rankGroup = 0;
    bool energyConditionsChanged=false;
    void observeEnergy(const sfas_window &w) {
        if(!w.power_group||!std::isfinite(w.power_mw)||w.power_mw<=0.||w.power_mw>35000.)return;
        if(!rankGroup)rankGroup=w.power_group;
        else if(w.power_group!=rankGroup)energyConditionsChanged=true;
    }
    sfas_energy_result energy{SFAS_E_NONE,NAN,NAN,NAN,NAN,NAN,0,0,0,0};
    double noise(double a,double b) const {return std::max(c.power_noise_mw,c.power_noise_frac*std::min(a,b));}
    bool robust(const Stat &s) const {
        const auto w=s.power();
        return std::isfinite(w) && s.maxp-s.minp<=3*noise(w,w);
    }
    bool inCohort(const Stat &s) const {return !energyConditionsChanged && rankGroup && s.group==rankGroup && robust(s);}
    bool lowerBounds(const Stat &a,const Stat &b) const {
        const double x=freqScore(a.k),y=freqScore(b.k);
        return x!=y ? x<y : a.k<b.k;
    }
    bool lowerPower(const Stat &a,const Stat &b) const {
        const double x=a.power(),y=b.power();
        return x!=y ? x<y : lowerBounds(a,b);
    }
    bool lowerCost(const Stat &a,const Stat &b) const {
        const double x=a.total.perFrame(),y=b.total.perFrame();
        return x!=y ? x<y : lowerPower(a,b);
    }
    void remember(const Stat &s) {
        if (!s.ok)return;
        if (!rankGroup && robust(s))rankGroup=s.group;
        for (auto &b:pool) if (b.k==s.k) {
            if (!inCohort(b) && inCohort(s)) b=s;
            return;
        }
        pool.push_back(s);
    }
};
extern "C" void sfas_config_default(sfas_config*out, double avg, double low) {
    if (out) *out={avg,low,300,80,5,6000000000ULL,.15,.05,100.,SFAS_OBJECTIVE_POWER};
}
extern "C" int sfas_measure_frames(const uint64_t*v, size_t n, sfas_metrics*out) {
    if (!v || !out || !n || n > SFAS_MAX_WINDOW_FRAMES)return SFAS_EINVAL;
    try {
        uint64_t sum = 0;
        std::vector<uint64_t>a(v, v + n);
        for (auto ns : a) {
            if (!ns || ns > UINT64_MAX - sum)return SFAS_EINVAL;
            sum += ns;
        }
        size_t tail = (n + 99) / 100;
        std::nth_element(a.begin(), a.end() - tail, a.end());
        uint64_t ts = 0;
        for (auto i = a.end() - tail; i != a.end(); ++i)ts += *i;
        *out = {n, tail, sum, 1.e9*n / sum, 1.e9*tail / ts};
        return SFAS_OK;
    } catch (...) {
        return SFAS_ENOMEM;
    }
}
extern "C" sfas_tuner *sfas_tuner_create(const sfas_config*c, const sfas_policy*p, size_t n) {
    if (!c || !p || !n || n > M || !std::isfinite(c->target_avg_fps) || !std::isfinite(c->target_low_fps) ||
            c->target_low_fps <= 0 || c->target_avg_fps < c->target_low_fps || c->target_avg_fps > 1000 ||
            c->min_frames < SFAS_MIN_FRAMES || c->min_frames > SFAS_MAX_WINDOW_FRAMES || c->min_duration_ns < 1000000000 ||
            (c->objective!=SFAS_OBJECTIVE_POWER && c->objective!=SFAS_OBJECTIVE_EFFICIENCY) ||
            c->max_windows < 12 || c->max_windows > 1024 || c->max_floor_steps > 256 || !std::isfinite(c->fps_hysteresis) ||
            c->fps_hysteresis < 0 || !std::isfinite(c->power_noise_mw) || c->power_noise_mw < 0 ||
            !std::isfinite(c->power_noise_frac) || c->power_noise_frac < 0)return nullptr;
    auto*t = new (std::nothrow)sfas_tuner;
    if (!t)return nullptr;
    try {
        t->c = *c;
        for (size_t i = 0; i < n; i++) {
            auto&a = p[i];
            if (!a.opp_khz || !a.opp_count || a.opp_count > SFAS_MAX_OPPS || a.baseline_min > a.baseline_max ||
                    a.baseline_max >= a.opp_count)throw 1;
            Domain d{{a.opp_khz, a.opp_khz + a.opp_count}, a.baseline_min, a.baseline_max};
            for (size_t j = 0; j < d.k.size(); j++)if (!d.k[j] || (j && d.k[j] <= d.k[j - 1]))throw 1;
            t->d.push_back(d);
            t->base[i] = d.lo;
            t->base[M + i] = d.hi;
        }
        t->pos = t->anchor = t->cur = t->base;
        t->seq.k = t->cur;
        return t;
    } catch (...) {
        delete t;
        return nullptr;
    }
}
extern "C" void sfas_tuner_destroy(sfas_tuner*t) {
    delete t;
}
namespace {
using T = sfas_tuner;
bool passesCap(const Stat &x,const Stat &ref) {
    using sfas_energy::allowed;
    return allowed(x.power(),ref.power()) && allowed(x.passes[0].mw(),ref.passes[0].mw()) &&
           allowed(x.passes[1].mw(),ref.passes[1].mw());
}
bool savesCost(const Stat &x,const Stat &ref) {
    using sfas_energy::costWin;
    return costWin(x.total.perFrame(),ref.total.perFrame()) &&
           costWin(x.passes[0].perFrame(),ref.passes[0].perFrame()) &&
           costWin(x.passes[1].perFrame(),ref.passes[1].perFrame());
}
void finish(T &t,bool budget) {
    if(t.finals.empty()){
        t.exit(SFAS_INCONCLUSIVE,budget?SFAS_STOP_BUDGET:SFAS_STOP_BAD_WINDOWS);
        return;
    }
    const Stat *pick=&t.finals.front(), *ref=nullptr;
    std::vector<const Stat*> cohort;
    for(const auto &x:t.finals){
        if(t.lowerBounds(x,*pick))pick=&x;
        if(!budget && t.inCohort(x) && x.passes[0].good() && x.passes[1].good()){
            cohort.push_back(&x);
            if(!ref||t.lowerPower(x,*ref))ref=&x;
        }
    }
    t.grade=SFAS_FRAME_FEASIBLE;
    t.energy.reason=(budget||t.energyConditionsChanged)?SFAS_E_UNVERIFIED:SFAS_E_NO_PAIR;
    if(cohort.size()>=2){
        pick=ref;
        t.energy.peers=uint16_t(cohort.size()-1);
        t.energy.reference_power_mw=ref->power();
        t.energy.reason=SFAS_E_TIE;
        // Reproduce the power direction on both passes; don't award a win if a
        // different peer is materially better on either pass.
        bool clearWin=false, reversed=false, costBlocked=false;
        for(const auto *x:cohort){
            if(x==ref)continue;
            bool wins=true;
            for(unsigned i=0;i<2;++i){
                const double a=ref->passes[i].mw(),b=x->passes[i].mw();
                wins &= b-a>t.noise(a,b)+1.e-8;
                reversed |= a-b>t.noise(a,b)+1.e-8;
            }
            clearWin |= wins;
            if(t.c.objective==SFAS_OBJECTIVE_EFFICIENCY && savesCost(*x,*ref)){
                if(!passesCap(*x,*ref))costBlocked=true;
                else if(pick==ref || t.lowerCost(*x,*pick))pick=x;
            }
        }
        if(pick!=ref){
            t.grade=SFAS_EFFICIENCY_COMPARED;
            t.energy.reason=SFAS_E_EFF_WIN;
        }else {
            if(clearWin&&!reversed)t.grade=SFAS_POWER_COMPARED;
            if(costBlocked)t.energy.reason=SFAS_E_POWER_GUARD;
            else if(t.c.objective==SFAS_OBJECTIVE_POWER && t.grade==SFAS_POWER_COMPARED)t.energy.reason=SFAS_E_POWER_FIRST;
        }
    }
    if(!budget && t.inCohort(*pick) && pick->passes[0].good() && pick->passes[1].good()){
        const auto &x=pick->total;
        t.energy.energy_mj=x.mj;
        t.energy.mj_per_frame=x.perFrame();
        t.energy.frames_per_joule=x.framesPerJoule();
        t.energy.verified_power_mw=x.mw();
        t.energy.duration_ns=x.ns;
        t.energy.presented=x.frames;
        t.energy.group=pick->group;
    }
    t.winner=*pick;
    t.hasWinner=true;
    t.state=SFAS_FINISHED;
    t.stop=budget?SFAS_STOP_BUDGET:SFAS_STOP_COMPLETE;
    t.emit(SFAS_HOLD,pick->k);
}
void verify(T&t) {
    if (t.pool.empty()) {
        t.exit(SFAS_INCONCLUSIVE, SFAS_STOP_BAD_WINDOWS);
        return;
    }
    std::vector<const Stat*> measured, fallback;
    for(const auto &x:t.pool)(t.inCohort(x)?measured:fallback).push_back(&x);
    std::sort(measured.begin(),measured.end(),[&](auto *a,auto *b){return t.lowerPower(*a,*b);});
    std::sort(fallback.begin(),fallback.end(),[&](auto *a,auto *b){return t.lowerBounds(*a,*b);});
    t.shortlist.clear();
    auto append=[&](const Stat *x){
        if(x && t.shortlist.size()<3 && std::find(t.shortlist.begin(),t.shortlist.end(),x->k)==t.shortlist.end())
            t.shortlist.push_back(x->k);
    };
    if(!measured.empty()){
        const Stat *ref=measured.front();
        append(ref);
        if(t.c.objective==SFAS_OBJECTIVE_EFFICIENCY){
            const Stat *inside=nullptr,*byCost=nullptr;
            for(const Stat *x:measured){
                if(x==ref)continue;
                if(!byCost||t.lowerCost(*x,*byCost))byCost=x;
                if(sfas_energy::allowed(x->power(),ref->power())&&(!inside||t.lowerCost(*x,*inside)))inside=x;
            }
            // Test a plausible efficiency winner and, if distinct, the lowest
            // provisional energy/frame even if its provisional power is too high.
            append(inside);
            append(byCost);
        }
        for(const auto *x:measured)append(x);
    }
    for(const auto *x:fallback)append(x);
    t.firstVerify.clear();
    t.verifyIdx = 0;
    t.second = false;
    t.emit(SFAS_VERIFY, t.shortlist.front());
}
void floorPlan(T&t) {
    auto n = t.d.size();
    while (t.turn < n) {
        unsigned j = unsigned(n) -1 - t.turn;
        auto k = t.anchor;
        unsigned max = std::min<unsigned>(t.c.max_floor_steps, k[M + j] - t.d[j].lo);
        if (t.floorStep < max) {
            k[j] = t.d[j].lo + (++t.floorStep);
            t.emit(SFAS_FLOOR, k);
            return;
        }
        t.turn++;
        t.floorStep = 0;
    }
    verify(t);
}
void startFloor(T&t) {
    t.anchor=t.pos;
    // If the current window already meets both targets, a speculative higher
    // floor has no purpose without comparable measured power. This does not
    // disable adjacent-cap backtesting or the A/B/A/B low-frame rescue.
    bool comparable=false;
    for(const auto &a:t.pool) if(a.k==t.anchor && t.inCohort(a)) {
        for(const auto &b:t.pool) if(a.k!=b.k && t.inCohort(b)) comparable=true;
    }
    if(!comparable){verify(t);return;}
    t.turn=t.floorStep=0;
    floorPlan(t);
}
void finePlan(T&t) {
    while (t.axis < t.d.size()) {
        unsigned j = unsigned(t.d.size()) - 1 -
                     t.axis;/* Start at the lowest passing coarse corner. Test one additional upward neighbour, then the next. */if (
                         t.up < 2 && t.pos[M + j] + t.up < t.d[j].hi) {
            auto k = t.pos;
            k[M + j] += ++t.up;
            t.emit(SFAS_FINE, k);
            return;
        }
        t.up = 0;
        t.axis++;
    }
    startFloor(t);
}
void coarsePlan(T&t) {
    for (unsigned j = t.axis; j < t.d.size(); j++, t.axis++) {
        if (t.pos[M + j] > t.pos[j]) {
            auto k = t.pos;
            --k[M + j];
            t.emit(SFAS_COARSE, k);
            return;
        }
    }
    t.axis = t.up = 0;
    finePlan(t);
}
void startCoarse(T&t) {
    t.alt = false;
    t.pos = t.anchor;
    t.axis = 0;
    coarsePlan(t);
}
// B differs from A in one floor only. There must be room for B/A/B plus normal verification.
void beginTrial(T &t, unsigned axis, const Key &a, T::Point at) {
    if (t.c.max_floor_steps == 0 || a[axis] >= a[M+axis] || t.used+3+6>t.c.max_windows) {
        if (!t.pool.empty()) verify(t); else t.exit(SFAS_INCONCLUSIVE,SFAS_STOP_BUDGET);
        return;
    }
    t.pair = {}; t.pair.active = true; t.pair.axis = axis; t.pair.a = a;
    t.pair.b = a; ++t.pair.b[axis]; t.pair.a1 = at;
    t.fb.response=SFAS_RESPONSE_TESTING; t.fb.domain_index=int32_t(axis); ++t.fb.trials;
    t.emit(SFAS_FLOOR,t.pair.b);
}
void rescue(T &t) {
    if (t.c.max_floor_steps) for (unsigned pos=0;pos<t.d.size();++pos) {
        unsigned j=unsigned(t.d.size())-1-pos;
        if (t.rescueTried[j] || t.base[j]>=t.base[M+j]) continue;
        t.rescueTried[j]=true;
        beginTrial(t,j,t.base,t.baseFailure);
        return;
    }
    t.exit(SFAS_INCONCLUSIVE,SFAS_STOP_NO_FLOOR_RESPONSE);
}
bool gain(double a,double b) {return b-a>=std::max(.5,.025*a);}
bool closeReading(double a,double b) {return std::abs(a-b)<=std::max(1.0,.05*std::min(a,b));}
void rejectTrial(T &t,bool missing,bool drift=false) {
    t.pair.active=false;
    t.fb.response=missing?SFAS_RESPONSE_DRIVER_UNKNOWN:SFAS_RESPONSE_NOT_REPRODUCED;
    if(missing) ++t.fb.inconclusive; else ++t.fb.rejected;
    if(drift) {t.exit(SFAS_INCONCLUSIVE,SFAS_STOP_PACING_SHIFT);return;}
    if(t.alt) {
        // A trial on another policy always starts from a fresh measured A, never from B.
        bool more=false;
        for(unsigned j=0;j<t.d.size();++j) if(!t.rescueTried[j]&&t.base[j]<t.base[M+j]) more=true;
        if(more) t.emit(SFAS_RECOVER,t.base); else t.exit(SFAS_INCONCLUSIVE,SFAS_STOP_NO_FLOOR_RESPONSE);
    } else t.emit(SFAS_RECOVER,t.pos);
}
void pairedStep(T &t,bool pass,const Stat &st) {
    auto &p=t.pair; const T::Point x{st.fps,st.low};
    if(t.phase==SFAS_FLOOR_REFERENCE) {
        // A suddenly passing again is a workload change, not a win attributable to B.
        if(pass||!closeReading(p.a1.fps,x.fps)||!closeReading(p.a1.low,x.low)) {
            rejectTrial(t,false,true);return;
        }
        p.a2=x; t.emit(SFAS_FLOOR_REPEAT,p.b);return;
    }
    if(!t.driverWitness){rejectTrial(t,true);return;}
    if(!pass){rejectTrial(t,false);return;}
    const auto &a=t.phase==SFAS_FLOOR?p.a1:p.a2;
    const bool slowerTail=p.a1.low<t.c.target_low_fps;
    const double aMetric=slowerTail?a.low:a.fps, bMetric=slowerTail?x.low:x.fps;
    if(!gain(aMetric,bMetric)){rejectTrial(t,false);return;}
    if(t.phase==SFAS_FLOOR){p.b1=x;t.emit(SFAS_FLOOR_REFERENCE,p.a);return;}
    if(!closeReading(p.b1.fps,x.fps)||!closeReading(p.b1.low,x.low)||
       !gain(std::max(slowerTail?p.a1.low:p.a1.fps,aMetric),std::min(slowerTail?p.b1.low:p.b1.fps,bMetric))) {
        rejectTrial(t,false);return;
    }
    ++t.fb.reproduced;t.fb.response=SFAS_RESPONSE_REPRODUCED;p.active=false;
    t.remember(st);
    if(t.alt){t.anchor=p.b;startCoarse(t);}else{t.pos=p.b;coarsePlan(t);}
}
void process(T&t, bool pass, const Stat&st) {
    if(t.phase==SFAS_RECHECK){t.phase=t.resumePhase;t.rechecked=true;}
    const bool exploratory=!t.pair.active && (t.phase==SFAS_BASELINE||t.phase==SFAS_COARSE||t.phase==SFAS_FINE||t.phase==SFAS_FLOOR||t.phase==SFAS_RECOVER);
    if(t.pacing.kind==pacing::SCENE_SHIFT){
        if(!exploratory || t.rechecked){t.exit(SFAS_INCONCLUSIVE,SFAS_STOP_PACING_SHIFT);return;}
        t.resumePhase=t.phase;++t.fb.transient_rechecks;t.emit(SFAS_RECHECK,t.cur);return;
    }
    if(exploratory&&!pass&&!t.rechecked&&t.pacing.kind==pacing::ISOLATED_TAIL){
        t.resumePhase=t.phase;++t.fb.transient_rechecks;t.emit(SFAS_RECHECK,t.cur);return;
    }
    if(t.pair.active){pairedStep(t,pass,st);return;}
    switch (t.phase) {
    case SFAS_BASELINE:
        if (!pass) {
            t.cadenceRun=t.pacing.kind==pacing::UNDER_TARGET_CADENCE?t.cadenceRun+1:0;
            if(t.cadenceRun>=2){t.exit(SFAS_INCONCLUSIVE,SFAS_STOP_CADENCE);return;}
            if (t.repeats++ < 1) {
                t.emit(SFAS_BASELINE, t.base);
                return;
            }
            if (st.fps < t.c.target_avg_fps * .75) {
                t.exit(SFAS_UNREACHABLE, SFAS_STOP_BASELINE_FAIL);
                return;
            }
            t.baseFailure={st.fps,st.low};
            t.alt = true;
            rescue(t);
            return;
        }
        t.remember(st);
        t.anchor = t.cur;
        startCoarse(t);
        return;
    case SFAS_COARSE:
        if (pass) {
            t.remember(st);
            t.pos = t.cur;
            coarsePlan(t);
        } else {
            t.frontier = t.cur;
            unsigned j = t.axis;
            if (st.fps >= t.c.target_avg_fps && st.low >= .85 * t.c.target_low_fps && t.c.max_floor_steps &&
                    t.cur[j] < t.cur[M + j]) {
                beginTrial(t,j,t.cur,{st.fps,st.low});
            } else t.emit(SFAS_RECOVER, t.pos);
        }
        return;
    case SFAS_RECOVER:
        if(t.alt){
            if(pass){t.exit(SFAS_INCONCLUSIVE,SFAS_STOP_PACING_SHIFT);return;}
            t.baseFailure={st.fps,st.low};rescue(t);return;
        }
        if (!pass) {
            t.exit(SFAS_INCONCLUSIVE, SFAS_STOP_BAD_WINDOWS);
            return;
        }
        t.remember(st);
        t.axis++;
        coarsePlan(t);
        return;
    case SFAS_FINE:
        if (pass)t.remember(st);
        finePlan(t);
        return;
    case SFAS_FLOOR:
        // This branch only compares power on a known feasible corner. It is not
        // evidence of a CPU bottleneck. Loss: leave the axis, don't try higher floors.
        if(pass)t.remember(st);
        else {++t.turn;t.floorStep=0;}
        floorPlan(t);return;
    case SFAS_VERIFY:
        if (!t.second) {
            t.firstVerify.push_back(st);
            if (++t.verifyIdx < t.shortlist.size()) {
                t.emit(SFAS_VERIFY, t.shortlist[t.verifyIdx]);
                return;
            }
            t.second = true;
            t.verifyIdx = t.shortlist.size() - 1;
            t.emit(SFAS_VERIFY, t.shortlist[t.verifyIdx]);
            return;
        }
        if (pass && t.firstVerify[t.verifyIdx].ok) {
            Stat s = t.firstVerify[t.verifyIdx];
            s.confirm(st);
            t.finals.push_back(s);
        }
        if (t.verifyIdx == 0)finish(t, false);
        else {
            --t.verifyIdx;
            t.emit(SFAS_VERIFY, t.shortlist[t.verifyIdx]);
        }
        return;
    default:
        t.exit(SFAS_INCONCLUSIVE, SFAS_STOP_BAD_WINDOWS);
    }
}
}
extern "C" int sfas_tuner_next(const sfas_tuner*t, sfas_candidate*o) {
    if (!t || !o)return SFAS_EINVAL;
    *o = {};
    o->ticket = t->ticket;
    o->phase = t->phase;
    o->n_policy = t->d.size();
    for (size_t i = 0; i < t->d.size(); i++) {
        o->min_idx[i] = t->cur[i];
        o->max_idx[i] = t->cur[M + i];
    }
    return SFAS_OK;
}
extern "C" int sfas_tuner_submit(sfas_tuner*t, uint64_t ticket, const sfas_window*w) {
    if (!t || !w)return SFAS_EINVAL;
    if (t->state != SFAS_RUNNING)return SFAS_ESTATE;
    if (t->ticket != ticket)return SFAS_ESTALE;
    try {
        t->used++;
        if (w->flags & SFAS_WIN_ABORT) {
            t->exit(SFAS_ABORTED, SFAS_STOP_EXTERNAL);
            return SFAS_OK;
        }
        if (w->flags & SFAS_WIN_HOT) {
            t->exit(SFAS_ABORTED, SFAS_STOP_THERMAL);
            return SFAS_OK;
        }
        sfas_metrics m{};
        if (!(w->flags & SFAS_WIN_STEADY) || w->n < t->c.min_frames ||
                sfas_measure_frames(w->present_dt_ns, w->n, &m) != SFAS_OK || m.duration_ns < t->c.min_duration_ns) {
            if (++t->bad >= 2 || t->used >= t->c.max_windows)t->exit(SFAS_INCONCLUSIVE, SFAS_STOP_BAD_WINDOWS);
            else t->ticket++;
            return SFAS_OK;
        }
        t->bad = 0;
        if(t->lastPeriod && w->display_period_ns && t->lastPeriod!=w->display_period_ns){
            t->exit(SFAS_INCONCLUSIVE,SFAS_STOP_PACING_SHIFT);return SFAS_OK;
        }
        t->lastPeriod=w->display_period_ns;
        t->pacing=pacing::assess(w->present_dt_ns,w->n,t->c.target_avg_fps,t->c.target_low_fps,m.avg_fps,m.low1_fps,w->display_period_ns);
        t->driverWitness=t->pair.active && (w->floor_report_mask & (1u<<t->pair.axis));
        const bool pass=pacing::targetsMet(m.avg_fps,m.low1_fps,t->c.target_avg_fps,t->c.target_low_fps);
        t->observeEnergy(*w);
        t->seq.add(pass,m,*w);
        Stat st = t->seq;
        if (!pass && !t->pair.active && t->phase!=SFAS_RECHECK && t->phase!=SFAS_VERIFY &&
            t->pacing.kind!=pacing::ISOLATED_TAIL && t->pacing.kind!=pacing::SCENE_SHIFT && t->pacing.kind!=pacing::UNDER_TARGET_CADENCE && t->seq.n == 1 && m.avg_fps + t->c.fps_hysteresis >= t->c.target_avg_fps &&
            m.low1_fps + t->c.fps_hysteresis >= t->c.target_low_fps && t->used + 8 < t->c.max_windows) {
            t->ticket++;
            return SFAS_OK;
        }
        if (t->phase != SFAS_VERIFY && t->seq.n == 2 && !st.ok && pass) {
            st = Stat{};
            st.k = t->cur;
            st.add(true, m, *w);
        }
        if (t->used >= t->c.max_windows && t->phase != SFAS_VERIFY) {
            finish(*t, true);
            return SFAS_OK;
        }
        if (!t->pair.active && t->phase != SFAS_VERIFY && t->used + 6 >= t->c.max_windows && !t->pool.empty()) {
            if (pass && t->pacing.kind!=pacing::SCENE_SHIFT)t->remember(st);
            verify(*t);
        } else process(*t, pass, st);
        if (t->state == SFAS_RUNNING && t->used >= t->c.max_windows)finish(*t, true);
        return SFAS_OK;
    } catch (...) {
        t->exit(SFAS_ABORTED, SFAS_STOP_EXTERNAL);
        return SFAS_ENOMEM;
    }
}
extern "C" int sfas_tuner_status(const sfas_tuner*t, sfas_status*out) {
    if (!t || !out)return SFAS_EINVAL;
    *out={t->state,t->stop,t->grade,t->used,t->c.max_windows-t->used,t->hasWinner?1:0,
          t->hasWinner?t->winner.fps:NAN,t->hasWinner?t->winner.low:NAN,t->energy.verified_power_mw,t->energy.group};
    return SFAS_OK;
}
extern "C" int sfas_tuner_feedback(const sfas_tuner*t,sfas_feedback*out) {
    if(!t||!out)return SFAS_EINVAL;
    *out=t->fb;return SFAS_OK;
}
extern "C" int sfas_tuner_energy(const sfas_tuner *t,sfas_energy_result *out) {
    if(!t||!out)return SFAS_EINVAL;
    *out=t->energy;
    return SFAS_OK;
}
extern "C" void sfas_tuner_abort(sfas_tuner*t) {
    if (t && t->state == SFAS_RUNNING)t->exit(SFAS_ABORTED, SFAS_STOP_EXTERNAL);
}
