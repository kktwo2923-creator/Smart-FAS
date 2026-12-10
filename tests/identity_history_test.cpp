#include "../native/app/session.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace sf;
static unsigned calls=0;
static uint64_t generation=123;
static int fake(const char*const*,size_t,sfas_identity *out){++calls;*out={};if(!generation)return SFAS_IDENTITY_FOREIGN;
 strcpy(out->package,"com.test.game");out->pid=321;out->start_ticks=generation;out->pid_confirmed=1;return SFAS_IDENTITY_CLEAR;}
int main(){
    umask(0077);char path[]="/tmp/sfas-visit-XXXXXX";assert(mkdtemp(path));
    Config c;c.games["com.test.game"]={"com.test.game",60,45};
    Recorder r(path);IdentitySampler sampler;sampler.probe=fake;
    const std::vector<const char*> allow{"com.test.game"};auto n=bootNs();
    auto a=sampler.sample(allow,n);assert(a.confirmed(n)&&calls==1);assert(sampler.sample(allow,n+500000000).pid==321&&calls==1);
    assert(!a.confirmed(n+identityTtlNs+1)&&a.fields(n+identityTtlNs+1).find("\"app_identity_pid\":null")!=Str::npos);
    Snap s;s.identity=a;s.state="waiting";s.controlGate="overlay";s.frameStatus="layer_unproven";
    r.noteGame(s,n);auto h=readLast(path,c);assert(h.find("\"pid\":321")!=Str::npos&&h.find("layer_unproven")!=Str::npos&&h.find("\"applied_seen\":false")!=Str::npos);
    assert(!s.foregroundRecognized&&!s.applied&&!s.checked);assert(r.journal.logs().find("\"event\":\"game_identity\"")!=Str::npos);
    s.applied=1;s.checked=n;s.pkg="com.other.game";r.noteGame(s,n+1);assert(readLast(path,c).find("\"applied_seen\":false")!=Str::npos);
    s.pkg=a.pkg;s.frameStatus="ok";s.controlGate="clear";r.noteGame(s,n+2);assert(readLast(path,c).find("\"applied_seen\":true")!=Str::npos);
    generation=0;Snap gone;gone.identity=sampler.sample(allow,n+1000000001);r.noteGame(gone,n+1000000002);assert(gone.identity.state=="not_target"&&!gone.applied);
    assert(readLast(path,c).find("\"applied_seen\":true")!=Str::npos);
    generation=124;s={};s.identity=sampler.sample(allow,n+2000000002);s.controlGate="overlay";s.frameStatus="modal_or_unknown_overlay";
    r.noteGame(s,n+2000000003);assert(readLast(path,c).find("\"applied_seen\":false")!=Str::npos);
    assert(readLast(path,Config{})=="null");assert(atomic(Str(path)+"/last_game","broken record\n"));assert(readLast(path,c)=="null");
    std::filesystem::remove_all(path);std::cout<<"PASS independent PID/TTL, unchanged control, saved visit, switch away, PID generation and invalid history\n";
}
