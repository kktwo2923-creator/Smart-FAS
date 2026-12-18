/*
 * P11 tracking contract regression.
 *
 * This test deliberately uses the existing app/session, assist, live, bounds
 * and tuner contracts.  It never calls the production dump readers or a
 * device node.  The one queue backend is replaced below so Queue::poll() can
 * be exercised without pidfd/perf/eBPF or an Android device.
 *
 * Parser-level WMS/HUD replay remains in native/frames/tests/hud_test.c.  The
 * fixture assertions here make sure the P11 contract is tied to that same
 * sanitized top-strip/stat-panel fixture rather than to a hand-written fake
 * window name.
 */
#define sfas_queue_open  p11_tracking_queue_open
#define sfas_queue_read  p11_tracking_queue_read
#define sfas_queue_close p11_tracking_queue_close
#define sfas_queue_status p11_tracking_queue_status
#include "../native/app/session.hpp"
#undef sfas_queue_open
#undef sfas_queue_read
#undef sfas_queue_close
#undef sfas_queue_status

#include <cassert>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace sf;
namespace fs = std::filesystem;

/* The renamed declarations came from sfas_queue.h.  Defining the opaque
 * object here keeps the real Queue implementation under test while replacing
 * only its kernel-facing backend. */
struct sfas_queue {
    uint32_t pid = 0;
    uint64_t generation = 0;
};

static unsigned queueOpens = 0;
static unsigned queueReads = 0;
static unsigned queueCloses = 0;

extern "C" int p11_tracking_queue_open(uint32_t pid, uint64_t generation,
                                        sfas_queue **out) {
    static sfas_queue slot;
    if (!out || !pid || !generation) {
        if (out) *out = nullptr;
        return 7; // Q_INVALID, only used by this fixture.
    }
    slot = {pid, generation};
    *out = &slot;
    ++queueOpens;
    return 0;
}

extern "C" int p11_tracking_queue_read(sfas_queue *q,
                                        sfas_queue_sample *out) {
    if (!q || !out) return 7;
    *out = {};
    ++queueReads;
    return 0;
}

extern "C" void p11_tracking_queue_close(sfas_queue *) {
    ++queueCloses;
}

extern "C" const char *p11_tracking_queue_status(int rc) {
    return rc == 0 ? "attached" : "invalid";
}


static constexpr const char *gamePackage = "com.tencent.lolm";
static constexpr const char *boot = "01234567-89ab-cdef-0123-456789abcdef";

static AppEvidence identity(const char *pkg, uint32_t pid, uint64_t generation,
                            int64_t at) {
    AppEvidence a;
    a.state = "confirmed";
    a.pkg = pkg;
    a.pid = pid;
    a.generation = generation;
    a.at = at;
    return a;
}

static fs::path tempDir(const char *tag) {
    std::string pattern = std::string("/tmp/sfas-p11-") + tag + "-XXXXXX";
    std::vector<char> name(pattern.begin(), pattern.end());
    name.push_back('\0');
    assert(mkdtemp(name.data()));
    return fs::path(name.data());
}

static std::string readText(const fs::path &p) {
    std::ifstream in(p);
    if (!in) return {};
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

static size_t occurrences(const std::string &s, const std::string &needle) {
    size_t n = 0, at = 0;
    while ((at = s.find(needle, at)) != std::string::npos) {
        ++n;
        at += needle.size();
    }
    return n;
}

static fs::path fixtureDir() {
#ifdef P11_TRACKING_FIXTURE_DIR
    return fs::path(P11_TRACKING_FIXTURE_DIR);
#else
    /* CMake normally supplies the absolute definition.  __FILE__ is a
     * useful source-tree fallback for a direct source-root build. */
    const fs::path fromSource = fs::path(__FILE__).parent_path().parent_path() /
                                "native/frames/tests/coloros";
    if (fs::exists(fromSource)) return fromSource;
    if(fs::exists("/fixtures"))return fs::path("/fixtures");
    return fs::path("native/frames/tests/coloros");
#endif
}

static void fixture_contract() {
    const fs::path root = fixtureDir();
    const std::string display = readText(root / "display.txt");
    const std::string visible = readText(root / "visible.txt");
    const std::string hudMatch = readText(root / "hud-match.txt");
    assert(!display.empty() && !visible.empty() && !hudMatch.empty());

    /* The WMS identity and the visible overlay are separate evidence.  The
     * fixture contains the exact vtools top strip and its zero-area helper;
     * hud_test.c is the parser-level test for the explicit accepted strategy. */
    assert(display.find("mFocusedApp=ActivityRecord") != std::string::npos);
    assert(display.find(gamePackage) != std::string::npos);
    assert(occurrences(visible, "com.omarea.vtools") >= 2);
    assert(visible.find("Requested w=595 h=38") != std::string::npos);
    assert(visible.find("Requested w=0 h=0") != std::string::npos);
    assert(hudMatch.find("com.omarea.vtools") != std::string::npos);
    assert(hudMatch.find("mFocusedApp") == std::string::npos ||
           display.find("mFocusedApp=ActivityRecord") != std::string::npos);
}

// Drive the production evidence tracker with a simulated process and a
// fresh frame. Platform/thermal/node gates are exercised by session_test.
static bool contractControlReady(const Snap &s,const AppEvidence &expected,int64_t now){
    TrackGate g;if(!g.bind(expected,now)||!g.same(s.identity,now)||!s.foregroundRecognized||s.frameStatus!="ok")return false;
    sfas_frame_batch b{};b.n=1;b.dt_ns[0]=16666667;b.last_present_ns=1000000000;b.refresh_period_ns=16666667;
    strcpy(b.pkg,s.pkg.c_str());strcpy(b.layer,"test");
    sfas_foreground f{};strcpy(f.pkg,b.pkg);f.gate=s.controlGate=="clear"?SFAS_GATE_CLEAR:SFAS_GATE_OVERLAY;
    f.frame_readable=1;f.hud_enabled=s.hudEnabled;f.hud_passed=s.hudPassed;strcpy(f.hud_reason,s.hudReason.c_str());
    return g.presentation(b,f,b.last_present_ns)&&g.ready(true,b.last_present_ns);
}

static void foreground_gate_contract() {
    const int64_t now = bootNs();
    const auto expected = identity(gamePackage, 990, 780, now);

    sfas_foreground raw{};
    std::strcpy(raw.pkg, gamePackage);
    raw.gate = SFAS_GATE_OVERLAY;
    raw.hud_enabled = 1;
    raw.hud_passed = 0;
    raw.frame_readable = 1;
    std::strcpy(raw.hud_reason, "eligible");

    Snap observing;
    observing.identity = expected;
    observing.foreground(raw);
    observing.frameStatus = "ok";
    assert(observing.foregroundRecognized);
    assert(observing.controlGate == "overlay");
    assert(!contractControlReady(observing, expected, now));

    /* A known, small, non-focus-stealing vtools strategy may be promoted only
     * by the explicit parser verdict, represented by hud_passed+verified. */
    raw.gate = SFAS_GATE_CLEAR;
    raw.hud_passed = 1;
    std::strcpy(raw.hud_reason, "verified");
    Snap ready;
    ready.identity = expected;
    ready.foreground(raw);
    ready.frameStatus = "ok";
    assert(ready.controlGate == "clear");
    assert(ready.hudPassed && ready.hudReason == "verified");
    assert(contractControlReady(ready, expected, now));

    /* Unknown/large-area/active or otherwise unapproved overlays must not be
     * upgraded merely because a caller copied gate=clear. */
    for (const char *reason : {"unknown_layer", "geometry", "modal", "identity"}) {
        Snap bad = ready;
        bad.hudPassed = false;
        bad.hudReason = reason;
        bad.controlGate = "clear";
        assert(!contractControlReady(bad, expected, now));
    }

    Snap focusStolen = ready;
    focusStolen.foregroundRecognized = false;
    focusStolen.controlGate = "unconfirmed";
    assert(!contractControlReady(focusStolen, expected, now));

    Snap generationChanged = ready;
    generationChanged.identity = identity(gamePackage, 990, 781, now);
    assert(!contractControlReady(generationChanged, expected, now));
}

static void queue_read_is_observation_only() {
    adapt::SubmitRate rate;
    adapt::Stats stats;
    sfas_queue_sample first{};
    first.count = 100;
    first.last_ns = 1000 * 1000 * 1000ULL;
    sfas_frame_batch firstBatch{};
    firstBatch.n = 20;
    firstBatch.last_present_ns = 1000 * 1000 * 1000LL;
    rate.feed(first, 1000 * 1000 * 1000LL, firstBatch, stats);

    sfas_queue_sample second{};
    second.count = 120;
    second.last_ns = 1800 * 1000 * 1000ULL;
    sfas_frame_batch secondBatch{};
    secondBatch.n = 20;
    secondBatch.last_present_ns = 1800 * 1000 * 1000LL;
    rate.feed(second, 1800 * 1000 * 1000LL, secondBatch, stats);

    assert(stats.queue == "ready");
    assert(std::isfinite(stats.submit) && stats.submit > 0.0);
    assert(stats.match.has_value() && *stats.match);

    /* No CPU bound was applied, so queue evidence cannot claim effective=true.
     * liveResult's applied count is the existing ownership/control boundary. */
    Live live;
    live.statusNs = 1800 * 1000 * 1000LL;
    live.confirmedNs = 1800 * 1000 * 1000LL;
    live.applied = 0;
    live.snapshot = "{\"state\":\"observe\"}";
    const auto notEffective = liveResult(std::optional<Live>(live), true,
                                         live.statusNs, true);
    assert(notEffective.find("\"effective\":false") != std::string::npos);

    live.applied = 2;
    const auto unowned = liveResult(std::optional<Live>(live), true,
                                    live.statusNs, false);
    assert(unowned.find("\"effective\":null") != std::string::npos);
}

static void queue_generation_retires_old_buffer() {
    queueOpens = queueReads = queueCloses = 0;
    adapt::Queue queue;
    adapt::Stats stats;
    sfas_frame_batch batch{};
    batch.n = 1;
    batch.last_present_ns = 1;

    const int64_t now = bootNs();
    const auto first = identity(gamePackage, 321, 1001, now);
    queue.poll(first, gamePackage, batch, stats);
    assert(queueOpens == 1 && queueReads == 1 && queue.q);
    assert(queue.q->pid == 321 && queue.q->generation == 1001);

    const auto oldReads = queueReads;
    const auto changed = identity(gamePackage, 654, 1002, now);
    queue.poll(changed, gamePackage, batch, stats);

    /* The current P10 Queue implementation closes and re-attaches in the same
     * poll.  The important invariant is that close happened before the new
     * generation was opened and the old handle was never read again. */
    assert(queueCloses == 1);
    assert(queueOpens == 2);
    assert(queueReads == oldReads + 1);
    assert(queue.q && queue.q->pid == 654 && queue.q->generation == 1002);

    AppEvidence gone;
    gone.state = "unknown";
    gone.pkg = gamePackage;
    gone.at = bootNs();
    queue.poll(gone, gamePackage, batch, stats);
    assert(queueCloses == 2 && !queue.q);
    assert(stats.queue == "identity_lost");

    /* A new confirmed generation can establish a fresh anchor; no stale rate
     * or old queue fd is carried across the loss. */
    queue.poll(changed, gamePackage, batch, stats);
    assert(queueOpens == 3 && queueReads == oldReads + 2);
    assert(queue.q && queue.q->generation == 1002);
}

static void session_and_last_game_generation_contract() {
    const fs::path dir = tempDir("identity");
    Config cfg;
    cfg.games[gamePackage] = Profile{gamePackage, 60, 50};
    Recorder recorder(dir.string());
    const int64_t now = bootNs();

    Snap old;
    old.pkg = gamePackage;
    old.identity = identity(gamePackage, 321, 1001, now);
    old.frameStatus = "ok";
    old.controlGate = "clear";
    old.applied = 2;
    old.checked = now;
    recorder.noteGame(old, now);
    const auto before = readLast(dir.string(), cfg);
    assert(before.find("\"pid\":321") != std::string::npos);
    assert(before.find("\"applied_seen\":true") != std::string::npos);

    Snap next = old;
    next.identity = identity(gamePackage, 654, 1002, now + 1);
    next.applied = 0;
    next.checked = 0;
    recorder.noteGame(next, now + 1);
    const auto after = readLast(dir.string(), cfg);
    assert(after.find("\"pid\":654") != std::string::npos);
    assert(after.find("\"pid\":321") == std::string::npos);
    assert(after.find("\"applied_seen\":false") != std::string::npos);

    fs::remove_all(dir);
}


/* A private in-memory NodeIo is enough to exercise the existing ownership
 * ledger.  It has no Android/sysfs access and deliberately records every
 * write/readback. */
struct MockNodeIo final : NodeIo {
    Pair value{100, 900};
    int writes = 0;
    int reads = 0;
    bool get(unsigned, Pair &out) override {
        ++reads;
        out = value;
        return true;
    }
    bool put(unsigned, bool floor, int64_t k) override {
        ++writes;
        value.at(floor) = k;
        return true;
    }
};

static void layered_lifecycle_and_node_ledger() {
    const fs::path dir = tempDir("lifecycle");
    MockNodeIo io;
    Ledger ledger(io, (dir / "owned").string(), boot);
    const Pair original = io.value;
    ledger.v.push_back({0, original, original});
    assert(ledger.pin());

    Recorder recorder(dir.string());
    const int64_t now = bootNs();
    Snap begin;
    begin.state = "tuning";
    begin.pkg = gamePackage;
    begin.identity = identity(gamePackage, 321, 1001, now);
    begin.foregroundRecognized = true;
    begin.controlGate = "clear";
    begin.frameStatus = "ok";
    begin.id = "p11-session-1";
    recorder.event("session_begin", begin, "contract_fixture");

    assert(contractControlReady(begin,begin.identity,now));
    recorder.event("control_ready",begin,"fixture");

    /* A candidate is still only a requested vector.  The only operation that
     * may turn it into cpu_applied is Ledger::apply(), followed by readback. */
    const std::vector<Pair> candidate{{200, 800}};
    assert(ledger.apply(candidate));
    assert(io.writes == 2);
    assert(ledger.validNow());
    assert(io.value == candidate[0]);

    Snap applied = begin;
    applied.applied = 2;
    applied.checked = now;
    applied.tag = limitsTag(ledger.v);
    recorder.event("cpu_applied", applied, "policy0=200..800 kHz");

    Live live;
    live.statusNs = now;
    live.confirmedNs = now;
    live.applied = applied.applied;
    live.limitsTag = applied.tag;
    live.snapshot = "{\"state\":\"tuning\",\"control_ready\":true}";
    const auto effective = liveResult(std::optional<Live>(live), true, now, true);
    assert(effective.find("\"effective\":true") != std::string::npos);

    /* Zero write frequency is not a takeover claim: no bound difference means
     * effective=false even if the process and status snapshot are fresh. */
    Live zero = live;
    zero.applied = 0;
    const auto notEffective = liveResult(std::optional<Live>(zero), true, now,
                                         true);
    assert(notEffective.find("\"effective\":false") != std::string::npos);

    const std::string logs = recorder.journal.logs();
    const auto sessionAt = logs.find("\"event\":\"session_begin\"");
    const auto appliedAt = logs.find("\"event\":\"cpu_applied\"");
    assert(sessionAt != std::string::npos && appliedAt != std::string::npos);
    assert(sessionAt < appliedAt);
    const auto readyAt=logs.find("\"event\":\"control_ready\"");
    assert(sessionAt<readyAt&&readyAt<appliedAt);

    /* An external value change is rejected before another write.  This is the
     * readback/ownership gate that a main-thread candidate handoff must use. */
    io.value.hi = 700;
    const int writesBeforeReject = io.writes;
    assert(!ledger.apply({{300, 700}}));
    assert(ledger.error == "external_policy_change");
    assert(io.writes == writesBeforeReject);

    fs::remove_all(dir);
}

static void feas_candidate_pressure_is_not_control() {
    MockNodeIo io;
    const fs::path dir = tempDir("feas");
    Ledger ledger(io, (dir / "owned").string(), boot);
    ledger.v.push_back({0, io.value, io.value});
    assert(ledger.pin());
    const int writesBefore = io.writes;

    uint32_t opp[] = {100, 200, 300, 400, 500, 600, 700, 800, 900};
    sfas_policy policy{opp, uint16_t(sizeof(opp) / sizeof(*opp)), 0,
                       uint16_t(sizeof(opp) / sizeof(*opp) - 1)};
    sfas_config cfg{};
    sfas_config_default(&cfg, 60, 50);
    auto tuner = std::unique_ptr<sfas_tuner, decltype(&sfas_tuner_destroy)>(
        sfas_tuner_create(&cfg, &policy, 1), sfas_tuner_destroy);
    assert(tuner);

    sfas_candidate one{};
    assert(sfas_tuner_next(tuner.get(), &one) == SFAS_OK);
    assert(one.n_policy == 1);
    assert(one.phase == SFAS_BASELINE);
    assert(one.min_idx[0] <= one.max_idx[0]);

    /* FEAS-style single-frame and five-frame pressure: submit only to the
     * pure tuner (which must reject an undersized window internally); do not
     * call Ledger::apply and do not infer an effective state. */
    const uint64_t single[] = {16666666};
    const uint64_t five[] = {16666666, 16666666, 16666666, 16666666, 16666666};
    sfas_window oneFrame{single, 1, SFAS_WIN_STEADY, NAN, 0, 8333333, 0};
    sfas_window fiveFrames{five, 5, SFAS_WIN_STEADY, NAN, 0, 8333333, 0};
    assert(sfas_tuner_submit(tuner.get(), one.ticket, &oneFrame) == SFAS_OK);
    sfas_candidate next{};
    assert(sfas_tuner_next(tuner.get(), &next) == SFAS_OK);
    assert(sfas_tuner_submit(tuner.get(), next.ticket, &fiveFrames) == SFAS_OK);
    assert(io.writes == writesBefore);

    sfas_status status{};
    assert(sfas_tuner_status(tuner.get(), &status) == SFAS_OK);
    assert(status.state == SFAS_RUNNING || status.state == SFAS_INCONCLUSIVE);
    assert(status.achieved == 0);
    assert(status.grade == SFAS_NO_RESULT);

    /* A pressure sample can be a candidate/telemetry input; it is not a node
     * ledger transaction and cannot create a cpu_applied/effective claim. */
    assert(ledger.validNow());
    fs::remove_all(dir);
}

int main() {
    fixture_contract();
    foreground_gate_contract();
    queue_read_is_observation_only();
    queue_generation_retires_old_buffer();
    session_and_last_game_generation_contract();
    layered_lifecycle_and_node_ledger();
    feas_candidate_pressure_is_not_control();
    std::cout << "PASS P11 tracking contracts: HUD gate, queue evidence, PID generation, "
                 "layered lifecycle, ledger readback, FEAS candidate-only pressure\n";
}
