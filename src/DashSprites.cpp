#include "DashSprites.hpp"
using namespace geode::prelude;
namespace fwc {
namespace {
constexpr int DashRotationTag=12; // verified GD 2.2081 start/stopDashing
CCRotateBy* dashRotation(CCAction* action){
    auto* repeat=typeinfo_cast<CCRepeatForever*>(action);
    return repeat?typeinfo_cast<CCRotateBy*>(repeat->getInnerAction()):nullptr;
}
}
void DashSpriteState::capture(CCNode* node){
    *this={};owner=node;if(!node)return;
    rotationX=node->getRotationX();rotationY=node->getRotationY();
    if(auto* action=node->getActionByTag(DashRotationTag)){
        if(auto* rotate=dashRotation(action)){
            spin.emplace();spin->capture(static_cast<CCRepeatForever*>(action),rotate);
            supported=spin->valid();
        }else supported=false;
    }
}
bool DashSpriteState::restore(CCNode* node) const{
    if(node!=owner||!supported)return false;
    if(!node)return true;
    // Only the native dash rotation is replaced. Other sprite effects keep
    // their own lifecycle; never copy CCNode bytes or retain an action graph.
    if(auto* current=node->getActionByTag(DashRotationTag)){
        if(!dashRotation(current))return false;
        node->stopAction(current);
    }
    if(spin){
        auto* rotate=CCRotateBy::create(spin->rotation.duration,spin->angleX,spin->angleY);
        if(!rotate)return false;
        auto* repeat=CCRepeatForever::create(rotate);if(!repeat)return false;
        repeat->setTag(DashRotationTag);node->runAction(repeat);
        spin->restore(repeat,rotate);
    }
    // Reapply the exact visible angle without advancing the action. A manual
    // update(elapsed/duration) would change rounding and first-tick behavior.
    node->setRotationX(rotationX);node->setRotationY(rotationY);
    return node->getRotationX()==rotationX&&node->getRotationY()==rotationY;
}
matjson::Value DashSpriteState::describe() const{
    auto json=matjson::makeObject({{"present",owner!=nullptr},{"supported",supported},{"rotation-x",rotationX},{"rotation-y",rotationY},{"dash-spin",spin.has_value()}});
    if(spin){
        auto interval=[](DashActionInterval const& s){return matjson::makeObject({{"duration",s.duration},{"elapsed",s.elapsed},{"speed",s.speed},{"first-tick",s.firstTick},{"tag",s.tag}});};
        json["repeat"]=interval(spin->repeat);json["rotation"]=interval(spin->rotation);
        json["angle-x"]=spin->angleX;json["angle-y"]=spin->angleY;json["start-x"]=spin->startX;json["start-y"]=spin->startY;
    }
    return json;
}
void DashSprites::capture(PlayerObject* player){
    sprites[0].capture(player?player->m_iconSprite:nullptr);
    sprites[1].capture(player?player->m_iconGlow:nullptr);
}
bool DashSprites::restore(PlayerObject* player) const{
    bool icon=sprites[0].restore(player?player->m_iconSprite:nullptr);
    bool glow=sprites[1].restore(player?player->m_iconGlow:nullptr);
    return icon&&glow;
}
matjson::Value DashSprites::describe() const{return matjson::makeObject({{"icon",sprites[0].describe()},{"glow",sprites[1].describe()}});}
}
