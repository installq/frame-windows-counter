#pragma once
#include "TrialPose.hpp"
#include "TrialOpaque.hpp"
#include <Geode/Geode.hpp>
#include <variant>
#include <array>
namespace fwc {
// Collision dictionaries contain frame/ID scalars as well as game-object
// references. Snapshot scalar values, not pointers to mutable CCInteger data.
struct TrialDictionary {
    using Value=std::variant<geode::Ref<cocos2d::CCObject>,int,float,double,bool,std::string>;
    struct Entry {std::variant<intptr_t,std::string> key;Value value;};
    std::vector<Entry> entries;
    static Value snapshot(cocos2d::CCObject* object){
        using namespace geode::prelude;
        if(auto* n=typeinfo_cast<CCInteger*>(object))return n->getValue();
        if(auto* n=typeinfo_cast<CCFloat*>(object))return n->getValue();
        if(auto* n=typeinfo_cast<CCDouble*>(object))return n->getValue();
        if(auto* n=typeinfo_cast<CCBool*>(object))return n->getValue();
        if(auto* n=typeinfo_cast<CCString*>(object))return std::string(n->getCString());
        return Ref<CCObject>(object);
    }
    static cocos2d::CCObject* object(Value const& stored){
        using namespace geode::prelude;
        return std::visit([](auto const& value)->CCObject*{
            using T=std::decay_t<decltype(value)>;
            if constexpr(std::is_same_v<T,int>)return CCInteger::create(value);
            else if constexpr(std::is_same_v<T,float>)return CCFloat::create(value);
            else if constexpr(std::is_same_v<T,double>)return CCDouble::create(value);
            else if constexpr(std::is_same_v<T,bool>)return CCBool::create(value);
            else if constexpr(std::is_same_v<T,std::string>)return CCString::create(value);
            else return value.data();
        },stored);
    }
    void capture(cocos2d::CCDictionary* dictionary){
        using namespace geode::prelude;
        entries.clear();if(!dictionary)return;entries.reserve(dictionary->count());
        auto add=[&](std::variant<intptr_t,std::string> key,CCObject* object){
            Entry entry;entry.key=std::move(key);
            entry.value=snapshot(object);
            entries.push_back(std::move(entry));
        };
        if(dictionary->m_eDictType==CCDictionary::kCCDictStr){
            for(auto [key,value]:CCDictionaryExt<std::string,CCObject*>(dictionary))add(key,value);
        }else{
            for(auto [key,value]:CCDictionaryExt<intptr_t,CCObject*>(dictionary))add(key,value);
        }
    }
    void restore(cocos2d::CCDictionary* dictionary) const{
        using namespace geode::prelude;
        if(!dictionary)return;dictionary->removeAllObjects();
        for(auto const& entry:entries){
            auto* object=TrialDictionary::object(entry.value);
            if(!object)continue;
            if(auto* key=std::get_if<intptr_t>(&entry.key))dictionary->setObject(object,*key);
            else dictionary->setObject(object,std::get<std::string>(entry.key));
        }
    }
};
struct TrialObjectArray {
    std::vector<TrialDictionary::Value> values;
    void capture(cocos2d::CCArray* array){
        values.clear();if(!array)return;values.reserve(array->count());
        for(unsigned i=0;i<array->count();++i)if(auto* object=array->objectAtIndex(i))values.push_back(TrialDictionary::snapshot(object));
    }
    void restore(cocos2d::CCArray* array) const{
        if(!array)return;array->removeAllObjects();
        for(auto const& value:values)if(auto* object=TrialDictionary::object(value))array->addObject(object);
    }
};
struct PlayerCollections {
    TrialArray<geode::Ref<cocos2d::CCObject>> rings;
    TrialObjectArray particles;
    TrialOpaqueValue<decltype(PlayerObject::m_unk958)> unknown;
    geode::Ref<CheckpointObject> pending;
    std::array<TrialDictionary,4> collisions;
    void capture(PlayerObject* p){
        rings.capture(p->m_touchingRings);
        particles.capture(p->m_particleSystems);unknown.capture(p->m_unk958);pending=p->m_pendingCheckpoint;
        collisions[0].capture(p->m_collisionLogTop);collisions[1].capture(p->m_collisionLogBottom);
        collisions[2].capture(p->m_collisionLogLeft);collisions[3].capture(p->m_collisionLogRight);
    }
    void restore(PlayerObject* p) const{
        rings.restore(p->m_touchingRings);
        particles.restore(p->m_particleSystems);unknown.restore(p->m_unk958);p->m_pendingCheckpoint=pending.data();
        collisions[0].restore(p->m_collisionLogTop);collisions[1].restore(p->m_collisionLogBottom);
        collisions[2].restore(p->m_collisionLogLeft);collisions[3].restore(p->m_collisionLogRight);
    }
};
}
