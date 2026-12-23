#pragma once
#include "Core.hpp"
#include <cmath>
#include <stdexcept>
namespace fwc {
constexpr int AlignmentSamples=100;
inline Frame alignmentOriginFrame(Frame recordedFirst,Frame nativeFirst,bool startPos){
    if(recordedFirst<0||nativeFirst<0)throw std::invalid_argument("Invalid alignment origin");
    // Mid-level recordings already describe a local origin. A full macro
    // starts at the native StartPos time and skips its earlier inputs.
    return startPos&&recordedFirst==0?nativeFirst:recordedFirst;
}
inline std::optional<std::size_t> alignmentFirstClick(Macro const& macro,Frame origin){
    for(std::size_t i=0;i<macro.inputs.size();++i)if(macro.inputs[i].down&&inputTime(macro.inputs[i],true)>=origin)return i;
    return {};
}
inline double alignmentPhase(int sample){
    if(sample<0||sample>=AlignmentSamples)throw std::out_of_range("Invalid alignment sample");
    return sample/double(AlignmentSamples);
}
inline Frame checkpointBoundary(double time,Frame first){
    if(!std::isfinite(time))throw std::invalid_argument("Invalid checkpoint time");
    return std::max(first,static_cast<Frame>(std::floor(time)));
}
inline bool onPhysicsBoundary(double time,double phase=0){return time-phase==std::floor(time-phase);}
inline double substepFraction(double event,double begin,double frames=1){
    if(!std::isfinite(event)||!std::isfinite(begin)||!std::isfinite(frames)||frames<=0||event<begin||event>=begin+frames)
        throw std::invalid_argument("Input outside the controlled physics interval");
    return (event-begin)/frames;
}
inline int alignmentDisplayKey(double width){
    if(!std::isfinite(width)||width<0)throw std::invalid_argument("Invalid alignment width");
    return static_cast<int>(std::floor(width*10+.5));
}
}
