#pragma once
#include "Core.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace fwc {
struct PlayerCenters {
    struct Point {double x=0,y=0;};
    std::array<Point,2> position{};
    std::array<bool,2> active{true,false};
};
using PathDistanceLimits=std::array<double,2>;
inline double endpointDistanceLimit(double verticalUnitsPerTick,int radius){
    auto travel=std::abs(verticalUnitsPerTick)*(radius+1);
    return std::isfinite(travel)?std::max(EndpointDistanceFloor,travel):EndpointDistanceFloor;
}
inline bool centersWithin(PlayerCenters const&,PlayerCenters const&,PathDistanceLimits const&);
inline bool centersWithin(PlayerCenters const&,PlayerCenters const&,double);
// Positions at settled 240 Hz boundaries and explicit CBF horizon instants.
// Comparison happens only at the survival endpoint, never mid-flight.
class ReferencePath {
    struct Sample {double frame;PlayerCenters centers;};
    std::vector<Sample> m_samples;
    bool m_completed=false;
public:
    void clear(){m_samples.clear();m_completed=false;}
    void add(double frame,PlayerCenters const& centers,bool completed=false){
        if(!m_samples.empty()&&frame<m_samples.back().frame)throw std::logic_error("Reference path moved backwards");
        if(!m_samples.empty()&&frame==m_samples.back().frame)m_samples.back().centers=centers;
        else m_samples.push_back({frame,centers});
        m_completed=m_completed||completed;
    }
    PlayerCenters const* at(double frame) const{
        if(m_samples.empty())return nullptr;
        if(m_completed&&frame>m_samples.back().frame)return &m_samples.back().centers;
        auto sample=std::lower_bound(m_samples.begin(),m_samples.end(),frame,[](auto const& s,double f){return s.frame<f;});
        return sample!=m_samples.end()&&sample->frame==frame?&sample->centers:nullptr;
    }
    struct Endpoint {
        PlayerCenters centers,before,after;
        bool interpolated=false;
        bool within(PlayerCenters const& actual,PathDistanceLimits const& limits) const{
            // Smooth motion uses fractional-time interpolation. A teleport or
            // dual transition keeps either adjacent observed state instead.
            if(!interpolated||centersWithin(before,after,DefaultPathDistance))return centersWithin(actual,centers,limits);
            return centersWithin(actual,before,limits)||centersWithin(actual,after,limits);
        }
        bool within(PlayerCenters const& actual,double limit) const{return within(actual,{limit,limit});}
    };
    std::optional<Endpoint> endpoint(double frame) const{
        if(auto* exact=at(frame))return Endpoint{*exact,*exact,*exact,false};
        auto hi=std::lower_bound(m_samples.begin(),m_samples.end(),frame,[](auto const& s,double f){return s.frame<f;});
        if(hi==m_samples.begin()||hi==m_samples.end())return {};
        auto const& a=*std::prev(hi);auto const& b=*hi;
        double mix=(frame-a.frame)/(b.frame-a.frame);
        Endpoint result{a.centers,a.centers,b.centers,true};
        for(std::size_t i=0;i<2;++i){
            result.centers.position[i].x=a.centers.position[i].x+(b.centers.position[i].x-a.centers.position[i].x)*mix;
            result.centers.position[i].y=a.centers.position[i].y+(b.centers.position[i].y-a.centers.position[i].y)*mix;
        }
        return result;
    }
};
inline bool centersWithin(PlayerCenters const& actual,PlayerCenters const& expected,PathDistanceLimits const& limits){
    for(int i=0;i<2;++i){
        if(!std::isfinite(limits[i])||limits[i]<=0)throw std::invalid_argument("Invalid path distance limit");
        if(actual.active[i]!=expected.active[i])return false;
        if(!actual.active[i])continue;
        auto a=actual.position[i],b=expected.position[i];
        if(!std::isfinite(a.x)||!std::isfinite(a.y)||!std::isfinite(b.x)||!std::isfinite(b.y)||std::hypot(a.x-b.x,a.y-b.y)>limits[i])return false;
    }
    return true;
}
inline bool centersWithin(PlayerCenters const& actual,PlayerCenters const& expected,double limit){
    return centersWithin(actual,expected,PathDistanceLimits{limit,limit});
}
}
