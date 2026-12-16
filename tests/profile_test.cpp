#include "../native/app/common.hpp"
#include <cassert>
#include <iostream>
using namespace sf;
int main(){
    Config c; const Str legacy="v 1\nmode control\nreplay 0\ngame com.sample.game 165 5\n";
    assert(parseConfig(legacy,c)&&encode(c)==legacy);
    const Str p="com.sample.game",power="power",eff="efficiency";
    for(Str bad:{"2","6","14","-1","01","1.0","1 ","+1","9",""}) {
        // The file parser accepts whitespace delimiters; a CLI argument is exactly one token.
        assert(parseConfig("v 4\nmode control\nreplay 0\ngame com.sample.game 165 5 power "+bad+"\n",c)==(bad=="1 "));
        assert(!updateProfile(c.games,p,"165","5",&eff,&bad));
    }
    assert(parseConfig(legacy,c));
    for(Str f:{"1","3","4","5","7","0"}){
        assert(updateProfile(c.games,p,"165","5",&power,&f));
        auto s=encode(c); assert(parseConfig(s,c));
        assert(c.games.at(p).features==unsigned(f[0]-'0'));
        if(f!="0"){
            assert(s.rfind("v 4\n",0)==0);
            assert(!parseConfig("v 3"+s.substr(3),c));
            assert(updateProfile(c.games,p,"165","5",nullptr)&&encode(c)==s);
        }
        assert(configJson(c).find("\"enhanced_api\":1")!=Str::npos);
        assert(configJson(c).find("\"features\":"+f)!=Str::npos);
    }
    assert(encode(c)==legacy);
    const Str yes="7"; c.cue=false;
    assert(updateProfile(c.games,p,"120","90",&eff,&yes));
    assert(updateProfile(c.games,"com.b","60","55",nullptr));
    assert(parseConfig(encode(c),c)&&!c.cue&&c.games.at(p).features==7&&c.games.at("com.b").features==0);
    assert(!parseConfig("v 4\nmode control\nreplay 0\ngame com.b 60 55 power 3 x",c));
    assert(!parseConfig("v 4\nmode control\nreplay 0\ngame com.b 60 55",c));
    std::cout<<"PASS enhanced profiles, atomic masks and v1-v3 rollback\n";
}
