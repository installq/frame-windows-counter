#pragma once
#include <optional>
#include <vector>
#include <algorithm>

namespace fwc {
template<class Layer,class Checkpoint>
void storePracticeCheckpoint(Layer* layer,Checkpoint* checkpoint){
    layer->storeCheckpoint(checkpoint);
    if(!layer->m_checkpointArray->containsObject(checkpoint))layer->m_checkpointArray->addObject(checkpoint);
    // Native markCheckpoint performs this AFTER storeCheckpoint. Merely
    // registering an inactive physical marker leaves the scene graph incomplete.
    if(auto* marker=checkpoint->m_physicalCheckpointObject)marker->activateObject();
    // Deliberately leave GD's separate StartPos snapshot untouched.
}
template<class Checkpoint>
Checkpoint* checkpointToLoad(bool internal,bool owns,Checkpoint* anchor,Checkpoint* requested){
    return internal&&owns&&anchor?anchor:requested;
}
// Checkpoints are native, non-copyable objects. Snapshot only the references
// and their order; CCArray::createWithArray deep-copies children via copy().
template<class Ref,class Array>
std::optional<std::vector<Ref>> retainCheckpointOrder(Array* array){
    std::vector<Ref> order;order.reserve(array->count());
    for(unsigned i=0;i<array->count();++i){
        auto* object=array->objectAtIndex(i);
        if(!object)return {};
        order.emplace_back(object);
    }
    return order;
}
template<class Array,class Ref>
void restoreCheckpointOrder(Array* array,std::vector<Ref> const& order){
    array->removeAllObjects();
    for(auto const& object:order)array->addObject(object.data());
}
inline constexpr unsigned CheckpointLimit=50;
// Keep references alive while selecting the oldest unpinned checkpoint. Only
// native removal is allowed to detach its marker/particle/atlas bookkeeping.
template<class Reference,class Layer,class Protected,class Removed,class Live>
bool trimCheckpointStack(Layer* layer,unsigned limit,Protected protectedPoint,Removed removed,Live live){
    if(!limit||!layer->m_checkpointArray)return false;
    auto* array=layer->m_checkpointArray;
    while(array->count()>limit){
        auto order=retainCheckpointOrder<Reference>(array);if(!order)return false;
        auto victim=std::find_if(order->begin(),order->end(),[&](auto const& ref){return !protectedPoint(ref.data());});
        if(victim==order->end())return false;
        auto* point=victim->data();
        std::vector<Reference> kept;kept.reserve(order->size()-1);
        for(auto const& ref:*order)if(ref.data()!=point)kept.push_back(ref);
        // removeCheckpoint(true) removes index zero. Reorder only references,
        // never the markers' actual CCNode parents or SpriteBatch children.
        array->removeAllObjects();array->addObject(point);
        for(auto const& ref:kept)array->addObject(ref.data());
        layer->removeCheckpoint(true);
        if(!live()||layer->m_checkpointArray!=array)return false;
        if(array->containsObject(point)){restoreCheckpointOrder(array,*order);return false;}
        removed(point);
        if(!live()||layer->m_checkpointArray!=array)return false;
        // A hook may have replaced/reordered/added checkpoints. Do not erase
        // its objects behind the native scene graph by rebuilding a stale list.
        if(array->count()!=kept.size())return false;
        for(unsigned i=0;i<kept.size();++i)if(array->objectAtIndex(i)!=kept[i].data())return false;
    }
    return true;
}
}
