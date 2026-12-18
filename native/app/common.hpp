#pragma once
#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include <csignal>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>
namespace sf {
using Str = std::string;
using Lines = std::istringstream;
#ifdef SFAS_SESSION_FIXTURE
extern int64_t fixtureNow;
inline int64_t mono() {
    return fixtureNow;
}
#else
inline int64_t mono() {
    timespec t {};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000LL+t.tv_nsec;
}
#endif
inline Str trim(Str s) {
    auto a = s.find_first_not_of(" \t\r\n");
    return a == Str::npos ? "" : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
inline Str read(const Str&p, size_t limit = 32768) {
    std::ifstream f(p);
    if (!f)return {};
    Str s;
    char buf[4096];
    while (f) {
        f.read(buf, sizeof buf);
        s.append(buf, static_cast<size_t>(f.gcount()));
        if (s.size() > limit)return {};
    }
    return trim(s);
}
inline std::optional<int64_t> integer(const Str&s) {
    if (s.empty() || s.size() > 19)return {};
    char *e = nullptr;
    errno = 0;
    long long v = strtoll(s.c_str(), &e, 10);
    if (errno || e == s.c_str() || *e)return {};
    return v;
}
inline bool allwrite(int fd, const Str&s) {
    size_t n = 0;
    while (n < s.size()) {
        auto r =::write(fd, s.data() + n, s.size() - n);
        if (r < 0 && errno == EINTR)continue;
        if (r <= 0)return false;
        n += r;
    }
    return true;
}
inline bool atomic(const Str&p, const Str&s, bool sync = true) {
    Str t = p + ".tmp.XXXXXX";
    int fd = mkstemp(t.data());
    if (fd < 0)return false;
    bool ok = allwrite(fd, s) && (!sync || fsync(fd) == 0);
    if (close(fd) != 0)ok = false;
    if (ok)ok = rename(t.c_str(), p.c_str()) == 0;
    if (!ok)unlink(t.c_str());
    else if (sync) {
        auto i = p.rfind('/');
        Str d = i == Str::npos ? "." : p.substr(0, i);
        int dir = open(d.c_str(), O_DIRECTORY | O_CLOEXEC);
        if (dir >= 0) {
            ok = fsync(dir) == 0;
            close(dir);
        } else ok = false;
    }
    return ok;
}
inline Str json(const Str&s) {
    Str r = "\"";
    char h[8];
    for (unsigned char c : s) {
        if (c == '\"' || c == '\\') {
            r += '\\';
            r += char(c);
        } else if (c < 32) {
            snprintf(h, sizeof h, "\\u%04x", int(c));
            r += h;
        } else r += char(c);
    }
    return r + '\"';
}
inline Str num(double v) {
    char x[64];
    if (!std::isfinite(v))return "null";
    snprintf(x, sizeof x, "%.3f", v);
    return x;
}
inline bool pkgok(const Str&s) {
    if (s.size() < 3 || s.size() > 200 || s.find('.') == Str::npos)return false;
    bool start = true;
    for (char c : s) {
        if (c == '.') {
            if (start)return false;
            start = true;
            continue;
        }
        bool a = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        if (!a && (start || !((c >= '0' && c <= '9') || c == '_')))return false;
        start = false;
    }
    return !start;
}
inline bool digits(const Str&s) {
    return !s.empty() && s.find_first_not_of("0123456789") == Str::npos;
}
inline bool objectiveOK(const Str &s) {return s=="power" || s=="efficiency";}
struct Options {
    bool autoLow=false;
    int marginX10=0, trimPm=0;
    Str style="balanced";
    bool powerGuard=true;
    bool custom()const{return autoLow||marginX10||trimPm||style!="balanced"||!powerGuard;}
    Str encode()const{
        return Str(autoLow?"1 ":"0 ")+std::to_string(marginX10)+" "+std::to_string(trimPm)+" "+style+(powerGuard?" 1":" 0");
    }
    Str fields()const{
        return Str(",\"auto_low\":")+(autoLow?"true":"false")+",\"margin_x10\":"+std::to_string(marginX10)+
            ",\"trim_pm\":"+std::to_string(trimPm)+",\"style\":"+json(style)+",\"power_guard\":"+(powerGuard?"true":"false");
    }
};
inline bool parseOptions(const Str &low,const Str &margin,const Str &trimPm,const Str &style,const Str &power,Options &out){
    const auto m=integer(margin),t=integer(trimPm);
    if(!m||*m<0||*m>30||margin!=std::to_string(*m)||!t||*t< -50||*t>10||trimPm!=std::to_string(*t)||
        (power!="0"&&power!="1")||(low!="0"&&low!="1")||(style!="safe"&&style!="balanced"&&style!="sport"))return false;
    out={low=="1",int(*m),int(*t),style,power=="1"};return true;
}
struct Profile {
    Str pkg;
    int target, low;
    Str objective = "power";
    unsigned features=0;
    Options options{};
};
constexpr unsigned Dynamic=1, AutoGear=2, QueueFrames=4;
inline bool featureOK(const Str &s){return s.size()==1 && Str("013457").find(s[0])!=Str::npos;}
inline bool updateProfile(std::map<Str,Profile> &games,const Str &p,const Str &a,const Str &l,const Str *objective,const Str *mask=nullptr) {
    auto aa=integer(a),ll=integer(l);
    auto i=games.find(p);
    if(!pkgok(p)||!digits(a)||!digits(l)||!aa||!ll||*aa<15||*aa>240||*ll<5||*ll>*aa||
       (i==games.end()&&games.size()>=32)||(objective&&!objectiveOK(*objective)))return false;
    Str pick=objective?*objective:i==games.end()?"power":i->second.objective;
    if(mask&&!featureOK(*mask))return false;
    unsigned bits=mask?unsigned((*mask)[0]-'0'):i==games.end()?0u:i->second.features;
    const auto opt=i==games.end()?Options{}:i->second.options;
    games[p]={p,int(*aa),int(*ll),std::move(pick),bits,opt};
    return true;
}
struct Config {
    Str mode = "off";
    bool replay = false;
    std::map<Str, Profile> games;
    bool cue=true, hud=false;
};
inline bool parseConfig(const Str&s, Config&out) {
    Config x;
    Lines l(s);
    Str line;
    bool mode=false,r=false,usesObjective=false,seenCue=false,seenHud=false;
    int version=0;
    while (std::getline(l,line)) {
        Lines f(line);
        Str k,a,b,c,extra;
        if (!(f>>k))continue;
        if (k=="v" && !version && (f>>a) && (a=="1"||a=="2"||a=="3"||((a=="4"||a=="5"||a=="6")&&x.games.empty())))version=a[0]-'0';
        else if(k=="hud"&&version==6&&!seenHud&&(f>>a)&&a=="1"){x.hud=true;seenHud=true;}
        else if(k=="cue"&&!seenCue&&(f>>a)&&(a=="0"||a=="1")){x.cue=a=="1";seenCue=true;}
        else if (k == "mode" && !mode && (f >> a) && (a == "off" || a == "observe" || a == "control")) {
            x.mode = a;
            mode = true;
        } else if (k == "replay" && !r && (f >> a) && (a == "0" || a == "1")) {
            x.replay = a == "1";
            r = true;
        } else if (k == "game" && (f >> a >> b >> c) && pkgok(a) && !x.games.count(a) && x.games.size() < 32 && digits(b) &&
                   digits(c)) {
            auto t = integer(b), lo = integer(c);
            if(!t||!lo||*t<15||*t>240||*lo<5||*lo>*t)return false;
            Str objective="power";
            if(f>>extra){
                if(!objectiveOK(extra))return false;
                usesObjective=true;
                objective=extra;
            }
            unsigned bits=0;
            if(version>=4){
                if(!(f>>extra)||!featureOK(extra))return false;
                bits=unsigned(extra[0]-'0');
            }
            Options opt;
            if(version>=5){
                Str al,m,pm,style,power;
                if(!(f>>al>>m>>pm>>style>>power)||!parseOptions(al,m,pm,style,power,opt))return false;
            }
            x.games.emplace(a,Profile{a,int(*t),int(*lo),std::move(objective),bits,opt});
        } else return false;
        if(f>>extra)return false;
    }
    if(!version||(version==6&&!seenHud)||(usesObjective&&version<2)||(seenCue&&version<3)||!mode||!r||
       (x.games.empty()&&x.mode!="off"))return false;
    out=std::move(x);
    return true;
}
inline Str encode(const Config &c) {
    bool hasPreference=false;
    for(const auto &[p,g]:c.games)hasPreference|=(g.objective!="power");
    bool enhanced=std::any_of(c.games.begin(),c.games.end(),[](const auto &x){return x.second.features!=0;});
    const bool v5=c.hud||std::any_of(c.games.begin(),c.games.end(),[](const auto &x){return x.second.options.custom();});
    enhanced|=v5;
    Str s=Str(c.hud?"v 6\nmode ":v5?"v 5\nmode ":enhanced?"v 4\nmode ":!c.cue?"v 3\nmode ":hasPreference?"v 2\nmode ":"v 1\nmode ")+c.mode+"\nreplay "+(c.replay?"1":"0")+"\n";
    if(c.hud)s+="hud 1\n";
    if(!c.cue)s+="cue 0\n";
    for(const auto &[p,g]:c.games){
        s+="game "+p+" "+std::to_string(g.target)+" "+std::to_string(g.low);
        if(enhanced||g.objective!="power")s+=" "+g.objective;
        if(enhanced)s+=" "+std::to_string(g.features);
        if(v5)s+=" "+g.options.encode();
        s+='\n';
    }
    return s;
}
inline Str configJson(const Config&c) {
    Str s=Str("{\"enhanced_api\":1,\"adaptive_api\":1,\"hud_api\":1,\"hud\":")+(c.hud?"true":"false")+",\"mode\":"+json(c.mode)+",\"replay\":"+(c.replay?"true":"false")+
       ",\"cue\":"+(c.cue?"true":"false")+",\"games\":[";
    for (auto&[p, g] : c.games) {
        if (s.back() != '[')s += ',';
        s += "{\"pkg\":" + json(p) + ",\"target\":" + std::to_string(g.target) + ",\"low\":" + std::to_string(g.low) +
             ",\"objective\":" + json(g.objective) + ",\"features\":"+std::to_string(g.features)+g.options.fields()+"}";
    }
    return s + "]}";
}
inline bool bootid(const Str&s) {
    return s.size() == 36 && s.find_first_not_of("0123456789abcdef-") == Str::npos;
}
// Bound the whole dumpsys call, not just the service timeout. No shell or user arguments.
inline Str thermalDump() {
    int p[2];
    if (pipe2(p, O_CLOEXEC))return {};
    pid_t pid = fork();
    if (pid == 0) {
        dup2(p[1], 1);
        int z = open("/dev/null", O_RDWR);
        if (z >= 0) {
            dup2(z, 0);
            dup2(z, 2);
        }
        close(p[0]);
        close(p[1]);
        execl("/system/bin/dumpsys", "dumpsys", "-t", "1", "thermalservice", (char*)nullptr);
        _exit(127);
    }
    close(p[1]);
    if (pid < 0) {
        close(p[0]);
        return {};
    }
    Str s;
    auto end = mono() + 1300000000;
    bool done = false;
    while (mono() < end) {
        pollfd f{p[0], POLLIN, 0};
        int ms = int((end - mono()) / 1000000);
        if (poll(&f, 1, std::max(0, ms)) <= 0)break;
        char b[4096];
        auto n =::read(p[0], b, sizeof b);
        if (n == 0) {
            done = true;
            break;
        }
        if (n < 0 || s.size() + n > 262144)break;
        s.append(b, n);
    }
    close(p[0]);
    if (!done)kill(pid, SIGKILL);
    int st = -1;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {} return done && st == 0 ? s : "";
}
inline int thermLevel(const Str&s) {
    Lines l(s);
    Str a;
    int lvl = -1;
    bool ready = false, over = false;
    while (std::getline(l, a)) {
        a = trim(a);
        if (a == "IsStatusOverride: false")over = true;
        if (a == "HAL Ready: true")ready = true;
        if (a.rfind("Thermal Status: ", 0) == 0) {
            auto n = integer(a.substr(16));
            if (n && *n >= 0 && *n <= 6)lvl = *n;
        }
    }
    return ready && over ? lvl : -1;
}
} // sf
