#include "../native/tuner/sfas_tuner.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>
using V = std::vector<uint64_t>;
static V frame(double fast, double slow) {
    V x(400, std::llround(1e9 / fast));
    for (int i = 0; i < 4; i++)x[99 + i * 100] = std::llround(1e9 / slow);
    return x;
}
static void metrics() {
    sfas_metrics m{};
    V v(300, 10000000);
    for (int i = 0; i < 3; i++)v[i] = 50000000;
    assert(!sfas_measure_frames(v.data(), v.size(), &m));
    assert(m.frames == 300 && m.slow_frames == 3 && std::abs(m.low1_fps - 20) < 1.e-6 &&
           std::abs(m.avg_fps - (300.e9 / 3.12e9)) < 1.e-6);
    v.push_back(25000000);
    assert(!sfas_measure_frames(v.data(), v.size(), &m) && m.slow_frames == 4);
    v[0] = 0;
    assert(sfas_measure_frames(v.data(), v.size(), &m) == SFAS_EINVAL);
    v = {UINT64_MAX, 2};
    assert(sfas_measure_frames(v.data(), v.size(), &m) == SFAS_EINVAL);
}
enum Model {ENERGY, NOPOWER, TAILONLY, EDGE, HOT, IMPOSSIBLE, CHANGEGROUP, TWO, TIGHT, NOISY, VERIFYFAIL, BAD, EXTERNAL};
static void scenario(Model m) {
    uint32_t khz[] = {300000, 500000, 700000, 900000, 1100000};
    sfas_policy p[] = { {khz, 5, 0, 4}, {khz, 5, 0, 4}};
    sfas_config c{};
    sfas_config_default(&c, 60, 50);
    c.min_duration_ns = 3000000000;
    c.max_floor_steps = 3;
    if (m == TIGHT)c.max_windows = 12;
    auto t = std::unique_ptr<sfas_tuner, decltype(&sfas_tuner_destroy)>(sfas_tuner_create(&c, p, m == TWO ? 2 : 1),
        sfas_tuner_destroy);
    assert(t);
    sfas_status st{};
    sfas_candidate k{};
    int rounds = 0, phaseMask = 0;
    std::vector<int> rev;
    for (;;) {
        assert(!sfas_tuner_status(t.get(), &st));
        assert(!sfas_tuner_next(t.get(), &k));
        if (st.state != SFAS_RUNNING)break;
        assert(++rounds <= int(c.max_windows));
        phaseMask |= 1 << k.phase;
        int hi = k.max_idx[0], lo = k.min_idx[0];
        for (int j = 0; j < k.n_policy; j++)assert(k.min_idx[j] <= k.max_idx[j] && k.max_idx[j] < 5);
        double av = hi >= 1 ? 72 : 42, lf = hi >= 1 ? 64 : 38;
        if (m == TAILONLY)lf = lo >= 1 ? 56 : 44;
        if (m == EDGE && hi == 1)lf = lo >= 1 ? 55 : 47;
        if (m == TWO) {
            av = hi >= 1 && k.max_idx[1] >= 2 ? 70 : 46;
            lf = av - 4;
        }
        if (m == IMPOSSIBLE)av = lf = 30;
        if (m == VERIFYFAIL && k.phase == SFAS_VERIFY)av = lf = 28;
        V dt = frame(av, lf);
        double power = hi == 2 ? 1900 : 2800 + hi * 150;
        power += lo * 220;
        if (m == EDGE)power = hi == 1 && lo == 1 ? 1500 : 4200 + hi * 300 + lo * 500;
        if (m == NOPOWER)power = NAN;
        if (m == NOISY)power = 2050 + hi * 12 + lo * 3;
        uint64_t group = m == CHANGEGROUP ? rounds : 11;
        unsigned flags = m == HOT ? SFAS_WIN_HOT : m == EXTERNAL ? SFAS_WIN_ABORT : m == BAD ? 0 : SFAS_WIN_STEADY;
        sfas_window w{dt.data(),dt.size(),flags,power,group,8333333u,(1u<<k.n_policy)-1u};
        if (rounds == 1)assert(sfas_tuner_submit(t.get(), k.ticket + 1, &w) == SFAS_ESTALE);
        if (k.phase == SFAS_VERIFY)rev.push_back(lo * 10 + hi);
        assert(!sfas_tuner_submit(t.get(), k.ticket, &w));
    }
    bool feasible = (m != HOT && m != IMPOSSIBLE && m != VERIFYFAIL && m != BAD && m != EXTERNAL);
    assert(bool(st.achieved) == feasible && ((k.phase == SFAS_HOLD) == feasible));
    if (feasible) {
        assert(st.avg_fps >= 60 && st.low1_fps >= 50 && rounds <= 80);
        assert(rev.size() >= 2);
        if (m != TIGHT)for (size_t i = 0; i < rev.size(); i++)assert(rev[i] == rev[rev.size() - i - 1]);
    }
    if (m == ENERGY) {
        assert(k.max_idx[0] == 2 && k.min_idx[0] == 0 && st.grade == SFAS_POWER_COMPARED && st.power_mw == 1900);
        assert(phaseMask & (1 << SFAS_FINE));
    }
    if (m == NOPOWER || m == NOISY || m == CHANGEGROUP)assert(st.grade == SFAS_FRAME_FEASIBLE);
    if (m == EDGE)assert(k.max_idx[0] == 1 && k.min_idx[0] == 1);
    if (m == TAILONLY)assert(k.min_idx[0] >= 1);
    if (m == TWO)assert(k.max_idx[1] >= 2);
    if (m == HOT)assert(st.stop == SFAS_STOP_THERMAL);
    if (m == IMPOSSIBLE)assert(st.state==SFAS_INCONCLUSIVE && st.stop==SFAS_STOP_CADENCE && rounds==2);
    if (m == VERIFYFAIL || m == BAD)assert(st.state == SFAS_INCONCLUSIVE);
    if (m == EXTERNAL)assert(st.state == SFAS_ABORTED);
    printf("model=%d windows=%d grade=%d state=%d hold=(%u,%u)\n", m, rounds, st.grade, st.state, k.min_idx[0],
           k.max_idx[0]);
}
int main() {
    metrics();
    for (int i = ENERGY; i <= EXTERNAL; i++)scenario(Model(i));
    puts("PASS 13 synthetic sessions + frametime/ABI boundaries");
}
