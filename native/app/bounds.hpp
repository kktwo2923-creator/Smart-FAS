#pragma once
#include "common.hpp"
namespace sf {
struct Pair {
    int64_t lo = 0, hi = 0;
    bool operator==(const Pair&o)const {
        return lo == o.lo && hi == o.hi;
    } bool operator!=(const Pair&o)const {
        return !(*this == o);
    }
};
struct Bound {
    unsigned id = 0;
    Pair base{}, last{};
};
struct NodeIo {
    virtual ~NodeIo() = default;
    virtual bool get(unsigned, Pair &) = 0;
    virtual bool put(unsigned, bool, int64_t) = 0;
};
struct SysIo: NodeIo {
    Str root;
    explicit SysIo(Str r = "/sys/devices/system/cpu/cpufreq"): root(std::move(r)) {} Str path(unsigned id,
            bool floor)const {
        return root + "/policy" + std::to_string(id) + "/scaling_" + (floor ? "min" : "max") + "_freq";
    } bool get(unsigned id, Pair&b)override {
        auto lo = integer(read(path(id, true))), hi = integer(read(path(id, false)));
        if (!lo || !hi || *lo <= 0 || *lo > *hi)return false;
        b = {*lo, *hi};
        return true;
    } bool put(unsigned id, bool floor, int64_t khz)override {
        int fd = open(path(id, floor).c_str(), O_WRONLY | O_CLOEXEC);
        if (fd < 0)return false;
        bool ok = allwrite(fd, std::to_string(khz) + "\n");
        return close(fd) == 0 && ok;
    }
};
// Journal BEFORE each single bound write; pre-write and intended values describe
// both crash outcomes. We never restore an externally changed value by guesswork.
struct Ledger {
    NodeIo &io;
    Str path, boot;
    std::vector<Bound> v;
    int in = -1;
    bool f = false;
    int64_t wanted = 0;
    Str error;
    Ledger(NodeIo&i, Str p, Str b): io(i), path(std::move(p)), boot(std::move(b)) {}
    bool save() {
        if (!bootid(boot)) {
            error = "boot_id_unavailable";
            return false;
        }
        Str s = "SF1 " + boot + "\n";
        for (auto&b : v)s += std::to_string(b.id) + " " + std::to_string(b.base.lo) + " " + std::to_string(
                b.base.hi) + " " + std::to_string(b.last.lo) + " " + std::to_string(b.last.hi) + "\n";
        if (in >= 0)s += "P " + std::to_string(in) + " " + std::to_string(f) + " " + std::to_string(wanted) + "\n";
        if (!atomic(path, s)) {
            error = "journal_io";
            return false;
        }
        return true;
    }
    bool validNow() {
        for (const auto&b : v) {
            Pair cur;
            if (!io.get(b.id, cur) || cur != b.last) {
                error = "external_policy_change";
                return false;
            }
        }
        return true;
    }
    bool apply(const std::vector<Pair> &to) {
        if (to.size() != v.size() || !validNow())return false;
        for (size_t i = 0; i < v.size(); i++) {
            auto&b = v[i];
            auto p = to[i];
            if (p.lo < b.base.lo || p.hi > b.base.hi || p.lo > p.hi) {
                error = "outside_snapshot";
                return false;
            }/* Widen first only as needed to avoid transient min > max. */bool seq[2] = {p.lo <= b.last.hi, p.lo > b.last.hi};
            for (bool floor : seq) {
                int64_t k = floor ? p.lo : p.hi;
                int64_t &last = floor ? b.last.lo : b.last.hi;
                if (k == last)continue;
                Pair now;
                if (!io.get(b.id, now) || now != b.last) {
                    error = "external_policy_change";
                    return false;
                }
                in = int(i);
                f = floor;
                wanted = k;
                if (!save())return false;
                if (!io.put(b.id, floor, k)) {
                    error = "policy_write_failed";
                    return false;
                }
                Pair expect = b.last;
                if (floor)expect.lo = k;
                else expect.hi = k;
                if (!io.get(b.id, now) || now != expect) {
                    error = "policy_readback_mismatch";
                    return false;
                }
                last = k;
                in = -1;
            }
        }
        if (!validNow())return false;
        return true;
    }
    enum Load {NONE, LOADED, OLD, BAD};
    Load load() {
        v.clear();
        in = -1;
        struct stat st {};
        if (lstat(path.c_str(), &st))return errno == ENOENT ? NONE : BAD;
        Lines s(read(path));
        Str h, b, line;
        if (!(s >> h >> b) || h != "SF1" || !bootid(b) || !bootid(boot))return BAD;
        if (b != boot)return OLD;
        std::getline(s, line);
        while (std::getline(s, line)) {
            if (line.empty())return BAD;
            Lines row(line);
            Str j, extra;
            if (line[0] == 'P') {
                int x = -1, y = -1;
                long long k = 0;
                if (in >= 0 || !(row >> j >> x >> y >> k) || j != "P" || x < 0 || size_t(x) >= v.size() || (y != 0 && y != 1) ||
                        k < v[x].base.lo || k > v[x].base.hi || (row >> extra))return BAD;
                in = x;
                f = y;
                wanted = k;
            } else {
                Bound a;
                if (in >= 0 || !(row >> a.id >> a.base.lo >> a.base.hi >> a.last.lo >> a.last.hi) || (row >> extra) || v.size() >= 16 ||
                        a.id >= 4096 || a.base.lo <= 0 || a.base.hi > 10000000 || a.last.lo < a.base.lo || a.last.hi > a.base.hi ||
                        a.last.lo > a.last.hi)return BAD;
                for (const auto&old : v)if (old.id == a.id)return BAD;
                v.push_back(a);
            }
        }
        return v.empty() ? BAD : LOADED;
    }
    bool recover() {
        auto l = load();
        if (l == NONE)return true;
        if (l == OLD)return unlink(path.c_str()) == 0;
        if (l == BAD) {
            error = "journal_invalid";
            return false;
        }
        bool ok = true;
        for (size_t i = 0; i < v.size(); i++) {
            const auto&b = v[i];
            for (bool floor : {
                        true, false
                    }) {
                int64_t old = floor ? b.base.lo : b.base.hi, last = floor ? b.last.lo : b.last.hi;
                bool pending = int(i) == in && floor == f;
                if (old == last && !pending)continue;
                Pair cur;
                if (!io.get(b.id, cur)) {
                    ok = false;
                    continue;
                }
                int64_t now = floor ? cur.lo : cur.hi;
                if (now == old || (now != last && (!pending || now != wanted))) {
                    continue;
                }
                // Do not move an external other bound to make room.
                if ((floor && old > cur.hi) || (!floor && old < cur.lo)) {
                    continue;
                }
                Pair before;
                if (!io.get(b.id, before) || before != cur) {
                    ok = false;
                    continue;
                }
                Pair after;
                if (!io.put(b.id, floor, old) || !io.get(b.id, after) || (floor ? after.lo : after.hi) != old)ok = false;
            }
        }
        if (ok && unlink(path.c_str()) != 0 && errno != ENOENT)ok = false;
        if (!ok)error = "restore_unconfirmed";
        return ok;
    }
};
} // sf
