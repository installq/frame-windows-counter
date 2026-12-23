#pragma once
#include <map>
#include <string>
namespace fwc {
// A bad rebuilt checkpoint switches only this input/domain to fresh-prefix
// trials. A failing original path cannot be repaired by an infinite retry loop.
class RecoveryBudget {
    std::map<std::string,unsigned> attempts;
public:
    enum Decision {Rebuild,OriginTrials,Stop};
    void clear(){attempts.clear();}
    Decision next(std::string const& key,bool cbf=false,bool integrity=false){
        // Ordinary CBF baseline recovery retains its existing reference search.
        // An execution-integrity fault instead escalates to a fresh origin
        // prefix for this input, then stops if even that path is inconsistent.
        if(cbf&&!integrity)return Rebuild;
        auto n=++attempts[(integrity?"integrity:":"")+key];
        return n==1?Rebuild:n==2?OriginTrials:Stop;
    }
};
}
