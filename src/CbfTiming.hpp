#pragma once
#include "Core.hpp"
#include <cmath>
#include <algorithm>
#include <stdexcept>
#include <limits>
namespace fwc {
inline double cbfBoundaryGuard(int steps){
    if(!validCbfBisectionSteps(steps))throw std::invalid_argument("CBF bisection steps must be between 10 and 20");
    return std::ldexp(1.,2-steps); // 240 Hz frames: 1 / 2^(steps - 2)
}
inline const double CbfBoundaryGuard = cbfBoundaryGuard(CbfBisectionSteps);
inline constexpr char LegacyCbfTimestampPolicy[] = "CBF fractions below 1/256 frame use 1/256 frame; other representable fractions unchanged";
inline constexpr char PriorBoundaryCbfTimestampPolicy[] = "exact tick-boundary commands use native command-end dispatch without a zero CBF substep; nonzero fractions below 1/256 use 1/256";
inline constexpr char SmallGuardCbfTimestampPolicy[] = "exact tick-boundary commands use native command-end dispatch without a zero CBF substep; nonzero fractions below 1/4096 use 1/4096";
inline constexpr char CbfTimestampPolicy[] = "exact tick-boundary commands use native command-end dispatch without a zero CBF substep; nonzero fraction guard is 1/2^(cbf-bisection-steps-2) frame";
inline constexpr char const* cbfTimestampPolicyForSolver(int solver){return solver>=28?CbfTimestampPolicy:solver>=27?SmallGuardCbfTimestampPolicy:solver>=25?PriorBoundaryCbfTimestampPolicy:LegacyCbfTimestampPolicy;}
inline constexpr char CbfClockPolicy[] = "FWC cocos2d::CCScheduler::update before CBF; controlled QPC per simulated tick";
inline constexpr char TrialIntegrityPolicy[] = "verified CBF clock and accepted command; same snapshot and executed-prefix state; invalid trials discarded before outcome";
inline constexpr char CbfResumePolicy[] = "detect native first-frame reset each scheduler callback; prime without gameplay, macro inputs or Cocos actions; priming does not consume replay time";
inline constexpr char EndpointReferencePolicy[] = "reuse unshifted baseline boundary samples; interpolate fractional distance references; discontinuities use adjacent observed states; no per-endpoint control replay";
inline bool cbfPrimeRequired(bool started,bool requested,bool nativePrimed){return started&&(requested||!nativePrimed);}
inline bool cbfSameClock(double a,double b){
    if(!std::isfinite(a)||!std::isfinite(b))return false;
    auto spacing=[](double value){return std::nextafter(std::abs(value),INFINITY)-std::abs(value);};
    return std::abs(a-b)<=2*std::max(spacing(a),spacing(b));
}
struct CbfEventTime {Frame frame=0;double fraction=0;bool nativeBoundary=false;};
inline CbfEventTime cbfRecordedTime(Frame first,double begin,double end,int steps,double timestamp){
    if(!std::isfinite(begin)||!std::isfinite(end)||!std::isfinite(timestamp)||end<=begin||steps<1||steps>100000)
        throw std::invalid_argument("Invalid CBF recording clock interval");
    double step=(end-begin)/steps,delta=timestamp-begin;
    // This is the same interval test and modulo used by CBF buildStepQueue.
    // Do not substitute the time at which handleButton eventually executes.
    if(delta<0||delta>=end-begin)throw std::invalid_argument("CBF event timestamp is outside its consumed frame interval");
    int index=0;while(index+1<steps&&!(delta<step*(index+1)))++index;
    double fraction=std::fmod(delta,step)/step;
    if(!std::isfinite(fraction)||fraction<0||fraction>=1)throw std::invalid_argument("Invalid CBF input fraction");
    return {first+index,fraction};
}
inline bool cbfQueuedClockMatches(Frame tick,double begin,double end,double timestamp,Frame capturedTick,double capturedBegin,double nativeEnd,int steps,bool substep,double nativeTimestamp,CbfEventTime const& accepted){
    if(!substep||accepted.nativeBoundary||capturedTick!=tick||steps<1||!cbfSameClock(capturedBegin,begin)||!cbfSameClock(nativeEnd,end)||!cbfSameClock(nativeTimestamp,timestamp))return false;
    try{
        auto intended=cbfRecordedTime(tick,begin,end,steps,timestamp);
        return accepted.frame==intended.frame&&std::abs(accepted.fraction-intended.fraction)<1e-9;
    }catch(std::exception const&){return false;}
}
inline bool cbfBoundaryClockMatches(Frame tick,double begin,double end,Frame capturedTick,double capturedBegin,double nativeEnd,int steps){
    // buildStepQueue has already advanced native lastFrameTime to end by
    // command dispatch. Validate the captured start, not that mutable value.
    return steps==1&&capturedTick==tick&&cbfSameClock(capturedBegin,begin)&&cbfSameClock(nativeEnd,end);
}
inline double cbfPlaybackTimestamp(double begin,double end,double fraction,int steps=CbfBisectionSteps){
    if(!std::isfinite(begin)||!std::isfinite(end)||end<=begin||!std::isfinite(fraction)||fraction<0||fraction>=1)
        throw std::invalid_argument("Invalid CBF playback clock interval");
    // CBF v1.5.0 creates a FLT_MIN-sized substep for a timestamp exactly at
    // lastFrameTime. That degenerate PlayerObject::update can clear grounded
    // state before handleButton, producing isolated false alive/dead points.
    // Derive the requested guard from this run's frozen bisection count.
    // Small guards may remain in GD's .001 velocity dead band; do not widen.
    // Ordinary fractions stay intact. The monotone periodic mapping keeps
    // event order and every existing gap of at least one frame.
    double last=std::nextafter(end,begin);
    if(last<=begin)throw std::invalid_argument("CBF clock interval has no representable interior timestamp");
    double guard=cbfBoundaryGuard(steps);
    double timestamp=std::clamp(begin+(end-begin)*std::max(fraction,guard),begin,last);
    if(timestamp==begin)timestamp=std::clamp(begin+(end-begin)*guard,std::nextafter(begin,end),last);
    return timestamp;
}
struct CbfFrameClock {
    Frame first=0;double begin=0;bool captured=false;
    void clear(){captured=false;}
    void capture(Frame frame,double lastFrameTime){first=frame;begin=lastFrameTime;captured=std::isfinite(begin);}
    CbfEventTime accepted(double currentFrameTime,int liveStepCount,double originalTimestamp) const{
        if(!captured)throw std::invalid_argument("CBF recording frame start was not captured before scheduling");
        return cbfRecordedTime(first,begin,currentFrameTime,liveStepCount,originalTimestamp);
    }
};
}
