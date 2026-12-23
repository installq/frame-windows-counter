#pragma once
#include "DashRotation.hpp"
#include <Geode/Geode.hpp>
#include <array>
#include <optional>

namespace fwc {
struct DashSpriteState {
    cocos2d::CCNode* owner=nullptr;
    float rotationX=0,rotationY=0;
    bool supported=true;
    std::optional<DashRotation> spin;
    void capture(cocos2d::CCNode*);
    bool restore(cocos2d::CCNode*) const;
    matjson::Value describe() const;
};
struct DashSprites {
    std::array<DashSpriteState,2> sprites;
    void capture(PlayerObject*);
    bool restore(PlayerObject*) const;
    bool valid() const{return sprites[0].supported&&sprites[1].supported;}
    matjson::Value describe() const;
};
}
