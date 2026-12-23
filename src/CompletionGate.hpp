#pragma once
#include <cstdint>
#include <optional>
namespace fwc {
inline constexpr char CompletionPolicy[]="Run succeeds at native ending request before animation/settlement; stale requests suppressed; current-tick death wins; Replay keeps native ending";
enum class EndAnimationAction {Native,CompleteTrial,Discard};
inline EndAnimationAction endAnimationAction(bool measuring,bool simulating,bool resetting){
    if(!measuring||resetting)return EndAnimationAction::Native;
    return simulating?EndAnimationAction::CompleteTrial:EndAnimationAction::Discard;
}
// Native levelComplete can be delivered by a delayed Cocos action, outside
// GJBaseGameLayer::update. Accept it only after THIS attempt entered the native
// ending, or when it is a direct completion inside the current physics tick.
struct CompletionGate {
    std::uint64_t attempt=0;
    std::optional<std::uint64_t> ending;
    void reset(){++attempt;ending.reset();}
    void arm(bool active,bool resetting){if(active&&!resetting)ending=attempt;}
    bool accepts(bool active,bool simulating,bool resetting) const{
        return active&&!resetting&&(simulating||(ending&&*ending==attempt));
    }
};
}
