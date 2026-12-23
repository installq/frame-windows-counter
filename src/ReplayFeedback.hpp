#pragma once
#include "Core.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace fwc {
inline std::string replayMillisecondsLabel(double frames){
    if(!std::isfinite(frames)||frames<0)throw std::invalid_argument("Invalid replay FW feedback");
    double fp=frames>0?TPS/frames:INFINITY;
    return formatDecimal(frames*1000./TPS,2)+" ms (~"+(std::isfinite(fp)?formatDecimal(fp,2):"inf")+" fp)";
}
// Presentation time only: advance once per display callback, never for every
// simulated physics tick. New inputs replace the previous value immediately.
struct ReplayFeedback {
    static constexpr double Hold=.10,Fade=.80;
    std::optional<double> frames;
    double age=Hold+Fade;
    void clear(){frames.reset();age=Hold+Fade;}
    void show(double value){
        if(!std::isfinite(value)||value<0)throw std::invalid_argument("Invalid replay FW feedback");
        frames=value;age=0;
    }
    void advance(double seconds){
        if(frames&&std::isfinite(seconds)&&seconds>0)age=std::min(Hold+Fade,age+seconds);
    }
    double opacity() const{return frames?std::clamp(1-(age-Hold)/Fade,0.,1.):0.;}
    bool showsMilliseconds(double threshold) const{
        return frames&&opacity()>0&&std::isfinite(threshold)&&threshold>=0&&*frames<=std::round(threshold*100)/100;
    }
};
struct ReplayFeedbackLines {
    ReplayFeedback framePulse,msPulse;
    void clear(){framePulse.clear();msPulse.clear();}
    void show(double value,double threshold){
        framePulse.show(value);
        if(framePulse.showsMilliseconds(threshold))msPulse.show(value);
    }
    void advance(double seconds){framePulse.advance(seconds);msPulse.advance(seconds);}
};
}
