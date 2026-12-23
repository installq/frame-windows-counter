#pragma once
namespace fwc {
// The current execution phase owns its mode. Poll at safe scheduler/gameplay
// boundaries: a setting callback can run before another mod applies its value.
template<class Read,class Write>
int guardCbfMode(bool enabled,bool hasBypass,Read&& read,Write&& write){
    int changes=0;
    auto enforce=[&](char const* key,bool expected){
        if(read(key)==expected)return;
        write(key,expected);++changes;
    };
    enforce("soft-toggle",!enabled);
    if(enabled){enforce("click-on-steps",false);enforce("precision-fix",true);}
    if(hasBypass)enforce("physics-bypass",false);
    return changes;
}
}
