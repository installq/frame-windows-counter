#pragma once
#include "PlayerStateFields.hpp"
#include <string>
#include <type_traits>
#include <cstring>
#include <string_view>
namespace fwc {
// Physics clocks/contact caches are not all in vanilla PlayerCheckpoint.
// Retain the original precision instead of inheriting the previous trial's
// terminal state or the native mode-switch/reset defaults.
template<class Player> struct TrialMotion {
#define FWC_DECLARE(name) decltype(Player::name) name{};
    FWC_TRIAL_MOTION_FIELDS(FWC_DECLARE)
#undef FWC_DECLARE
    void capture(Player const* player){
#define FWC_CAPTURE(name) name=player->name;
        FWC_TRIAL_MOTION_FIELDS(FWC_CAPTURE)
#undef FWC_CAPTURE
    }
    void restore(Player* player) const{
#define FWC_RESTORE(name) player->name=name;
        FWC_TRIAL_MOTION_FIELDS(FWC_RESTORE)
#undef FWC_RESTORE
    }
    std::string firstDifference(Player const* player) const{
        auto equal=[]<class T>(T const& a,T const& b){
            if constexpr(std::is_floating_point_v<T>)return std::memcmp(&a,&b,sizeof(T))==0;
            else if constexpr(std::is_arithmetic_v<T>||std::is_enum_v<T>)return a==b;
            else if constexpr(requires{a.c_str();a.size();})return std::string_view(a.c_str(),a.size())==std::string_view(b.c_str(),b.size());
            else if constexpr(requires{a.x;a.y;})return a.x==b.x&&a.y==b.y;
            else if constexpr(requires{a.r;a.g;a.b;})return a.r==b.r&&a.g==b.g&&a.b==b.b;
            else return true; // retained for restoration; no unsafe object-byte comparison
        };
#define FWC_COMPARE(name) if(!equal(name,player->name))return #name;
        FWC_TRIAL_MOTION_FIELDS(FWC_COMPARE)
#undef FWC_COMPARE
        return {};
    }
};
}
