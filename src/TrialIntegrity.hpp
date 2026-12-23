#pragma once
#include "Core.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <tuple>

namespace fwc {
enum class PrefixStage {FrameStart,BeforeCbfUpdate,BeforeInput};
struct PrefixScope {
    std::string macro;
    std::uintptr_t checkpoint=0;
    std::size_t input=0;
    bool cbf=false;
    bool operator==(PrefixScope const&) const = default;
};
struct IntegrityPlayer {
    bool active=false;
    double x=0,y=0,vy=0,rotationX=0,rotationY=0;
    std::uint32_t flags=0;
};
using IntegrityPlayers=std::array<IntegrityPlayer,2>;
struct PrefixDifference {
    std::size_t player=0;
    std::string field;
    IntegrityPlayer expected,actual;
};
// Only inputs already dispatched at this observation are part of its identity.
// FrameStart precedes command dispatch; BeforeCbfUpdate follows the native
// command-end drain, including inputs exactly on the current grid boundary.
// BeforeInput uses queue order and excludes the target itself.
using CausalInput=std::tuple<std::size_t,double,InputPhase>;
inline std::vector<CausalInput> causalPrefix(std::vector<ScheduledInput> const& schedule,PrefixStage stage,double time,std::size_t target,bool cbf=false){
    std::vector<CausalInput> events;
    bool found=stage!=PrefixStage::BeforeInput;
    for(auto const& event:schedule){
        if(event.endpoint)continue;
        if(stage==PrefixStage::BeforeInput&&event.index==target){found=true;break;}
        if(stage!=PrefixStage::BeforeInput&&(event.time>time||(event.time==time&&stage==PrefixStage::FrameStart)))break;
        events.emplace_back(event.index,event.time,cbf?InputPhase::TickStart:event.phase);
    }
    if(!found)throw std::logic_error("Integrity target absent from its schedule");
    return events;
}
inline double prefixPositionTolerance(double a,double b){
    auto spacing=[](double value){float magnitude=static_cast<float>(std::abs(value));return double(std::nextafter(magnitude,std::numeric_limits<float>::infinity())-magnitude);};
    return std::max({.02,4*spacing(a),4*spacing(b)});
}
inline std::optional<PrefixDifference> comparePrefixPlayers(IntegrityPlayers const& expected,IntegrityPlayers const& actual){
    for(std::size_t i=0;i<2;++i){
        auto const& a=expected[i];auto const& b=actual[i];
        auto fail=[&](char const* field){return std::optional(PrefixDifference{i,field,a,b});};
        if(a.active!=b.active)return fail("active-player");
        if(!a.active)continue;
        for(double value:{a.x,a.y,a.vy,a.rotationX,a.rotationY,b.x,b.y,b.vy,b.rotationX,b.rotationY})if(!std::isfinite(value))return fail("nonfinite-player-state");
        if(std::abs(a.x-b.x)>prefixPositionTolerance(a.x,b.x))return fail("x");
        if(std::abs(a.y-b.y)>prefixPositionTolerance(a.y,b.y))return fail("y");
        if(std::abs(a.vy-b.vy)>.0021)return fail("vertical-velocity");
        if(std::abs(a.rotationX-b.rotationX)>.05||std::abs(a.rotationY-b.rotationY)>.05)return fail("rotation");
        if(a.flags!=b.flags)return fail("physics-flags");
    }
    return {};
}
class PrefixAudit {
    std::optional<PrefixScope> m_scope;
    // Intern histories once, rather than copying a long macro prefix into
    // every sample. The normal single-input trial family has one history.
    std::vector<std::vector<CausalInput>> m_prefixes;
    using Key=std::tuple<PrefixStage,double,std::size_t>;
    std::map<Key,IntegrityPlayers> m_samples;
public:
    void reset(){m_scope.reset();m_prefixes.clear();m_samples.clear();}
    std::optional<PrefixDifference> observe(PrefixScope const& scope,std::vector<ScheduledInput> const& schedule,PrefixStage stage,double time,IntegrityPlayers const& state){
        if(!m_scope||*m_scope!=scope){reset();m_scope=scope;}
        auto prefix=causalPrefix(schedule,stage,time,scope.input,scope.cbf);
        auto history=std::find(m_prefixes.begin(),m_prefixes.end(),prefix);
        if(history==m_prefixes.end()){
            if(m_prefixes.size()>=16){m_prefixes.clear();m_samples.clear();}
            m_prefixes.push_back(std::move(prefix));history=m_prefixes.end()-1;
        }
        Key key{stage,time,std::size_t(history-m_prefixes.begin())};
        if(auto found=m_samples.find(key);found!=m_samples.end())return comparePrefixPlayers(found->second,state);
        if(auto invalid=comparePrefixPlayers(state,state))return invalid;
        if(m_samples.size()>=512)m_samples.erase(m_samples.begin());
        m_samples.emplace(key,state);return {};
    }
};
}
