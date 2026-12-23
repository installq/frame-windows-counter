#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace fwc {
// Match an actual on/off switch. A TPS number, FPS bypass or a hotkey
// controlling the setting must never be changed.
inline std::string compactSettingName(std::string_view key){
    std::string out;
    for(char c:key){
        if(c==' '||c=='_'||c=='-'||c=='.')continue;
        out+=char(c>='A'&&c<='Z'?c+32:c);
    }
    return out;
}
inline bool physicsBypassKey(std::string_view key){
    auto s=compactSettingName(key);
    std::string_view name=s;
    if(name.starts_with("global"))name.remove_prefix(6);
    if(name.starts_with("enable"))name.remove_prefix(6);
    if(name.ends_with("toggle"))name.remove_suffix(6);
    else if(name.ends_with("enabled"))name.remove_suffix(7);
    return name=="physicsbypass"||name=="tpsbypass";
}

struct BypassSwitch {
    std::string name;
    std::function<bool()> read;
    std::function<void(bool)> write;
    bool original=false;
};
class PhysicsBypass {
    std::vector<BypassSwitch> switches;
public:
    // Snapshot every switch before changing any. Separate menus may share
    // the same underlying setting, or change each other via callbacks.
    void add(BypassSwitch item){
        item.original=item.read();
        switches.push_back(std::move(item));
    }
    std::string enforce(){
        for(auto& item:switches){
            if(!item.read())continue;
            item.write(false);
            if(item.read())return item.name;
        }
        return {};
    }
    std::string restore(){
        std::vector<BypassSwitch> saved;
        saved.swap(switches);
        for(auto i=saved.rbegin();i!=saved.rend();++i)
            if(i->read()!=i->original)i->write(i->original);
        for(auto& item:saved)if(item.read()!=item.original)return item.name;
        return {};
    }
    std::string begin();
};
}
