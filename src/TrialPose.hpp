#pragma once
#include <utility>
#include <type_traits>
#include <vector>
namespace fwc {
// Native practice mode may quantize position/rotation or start a fresh pose.
// Save both the Cocos transform and the player's separate typed physics fields.
template<class Player> struct TrialPose {
    std::remove_cvref_t<decltype(std::declval<Player&>().getPosition())> position{};
    float rotationX=0,rotationY=0,scaleX=1,scaleY=1,skewX=0,skewY=0;
    void capture(Player* player){
        position=player->getPosition();rotationX=player->getRotationX();rotationY=player->getRotationY();
        scaleX=player->getScaleX();scaleY=player->getScaleY();skewX=player->getSkewX();skewY=player->getSkewY();
    }
    void restore(Player* player) const{
        player->setPosition(position);player->setScaleX(scaleX);player->setScaleY(scaleY);
        player->setSkewX(skewX);player->setSkewY(skewY);
        // Use GameObject's virtual setRotation to invalidate its collision box,
        // then preserve an asymmetric Y rotation if there was one.
        player->setRotation(rotationX);player->setRotationY(rotationY);
        if constexpr(requires{player->m_isObjectRectDirty;player->m_isOrientedBoxDirty;}){
            player->m_isObjectRectDirty=true;player->m_isOrientedBoxDirty=true;
        }
    }
};
// Never alias a live CCArray or use CCArray::copy on non-copyable game nodes.
template<class Reference> struct TrialArray {
    std::vector<Reference> contents;
    template<class Array> void capture(Array* array){
        contents.clear();if(!array)return;contents.reserve(array->count());
        for(unsigned i=0;i<array->count();++i)if(auto* object=array->objectAtIndex(i))contents.emplace_back(object);
    }
    template<class Array> void restore(Array* array) const{
        if(!array)return;array->removeAllObjects();
        for(auto const& object:contents)array->addObject(object.data());
    }
};
}
