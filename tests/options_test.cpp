#include "../native/app/common.hpp"
#include <cassert>
#include <iostream>
using namespace sf;
int main(){
    Config c; const Str pkg="com.sample.game";
    const Str old="v 4\nmode control\nreplay 0\ncue 0\ngame com.sample.game 165 5 power 7\n";
    assert(parseConfig(old,c)&&encode(c)==old);
    const Str head="v 5\nmode control\nreplay 0\ncue 0\ngame com.sample.game 165 5 power 7 ";
    const Str newer=head+"1 10 -5 safe 1\n";
    assert(parseConfig(newer,c));
    assert(encode(c)==newer);
    assert(!c.hud);c.hud=true;const auto compat=encode(c);
    assert(compat.rfind("v 6\n",0)==0&&parseConfig(compat,c)&&c.hud);
    assert(configJson(c).find("\"hud_api\":1,\"hud\":true")!=Str::npos);
    assert(!parseConfig(newer+"hud 1\n",c));
    assert(!parseConfig("v 6"+newer.substr(3),c));
    assert(!parseConfig(compat+"hud 1\n",c)&&!parseConfig(compat+"hud 0\n",c));
    assert(c.hud&&encode(c)==compat);c.hud=false;assert(encode(c)==newer);
    assert(configJson(c).find("\"adaptive_api\":1")!=Str::npos);
    assert(configJson(c).find("\"auto_low\":true")!=Str::npos);
    assert(updateProfile(c.games,pkg,"165","5",nullptr)&&encode(c)==newer);
    for(Str bad:{"1 31 0 safe 1","0 10 11 sport 1","1 0 -51 safe 0","1 0 -0 balanced 1","0 0 +1 safe 1","0 0 0 x 1","1 0 0 sport","0 0 0 safe 2","0 0 0 safe 1 extra","0 00 0 safe 1","2 0 0 safe 1"}){
        assert(!parseConfig(head+bad,c));assert(encode(c)==newer);
    }
    assert(!parseConfig("v 4"+newer.substr(3),c));
    assert(parseConfig(head+"0 0 0 balanced 1",c)&&encode(c)==old);
    for(auto style:{"safe","balanced","sport"})for(auto m:{0,30})for(auto t:{-50,0,10}){
        auto raw=head+"1 "+std::to_string(m)+" "+std::to_string(t)+" "+style+" 0\n";
        assert(parseConfig(raw,c)&&encode(c)==raw);
    }
    std::cout<<"PASS v5 canonical types, atomic validation, preference retention, legacy v4 roundtrip\n";
}
