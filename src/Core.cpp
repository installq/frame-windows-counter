#include "Core.hpp"
#include <algorithm>
#include <cmath>
#include <charconv>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <cstdlib>
#include <limits>

namespace fwc {
char const* phaseName(InputPhase phase){
    switch(phase){
    case InputPhase::TickStart:return "tick-start";
    case InputPhase::CommandStart:return "command-start";
    case InputPhase::Queue:return "queue";
    case InputPhase::QueueEnd:return "queue-end";
    case InputPhase::CommandEnd:return "command-end";
    }
    return "invalid";
}
std::string Config::key(bool includePrecision) const {
    if(optimize)return "optimize-F"+std::to_string(radius);
    if(accurate)return "accurate-F"+std::to_string(radius);
    return std::string(cbf ? "cbf-fast" : "fast") + (swa ? "-swa" : "-multi") + "-F" + std::to_string(radius)+(compareRelease?"-rc":"")+(freshCbf?"-fresh":"")+(cbf&&includePrecision?"-b"+std::to_string(bisectionSteps):"");
}
std::string profileFileName(std::string const& hash,Config const& c,std::string const& level,int accurateVersion,int solverVersion,double pathDistance){
    // Keep Windows' save paths short. The complete revision fingerprint is
    // stored and verified in the profile, rather than trusting this tag alone.
    std::string distance;
    // The unsuffixed file has always meant 30. Keep that identity when the
    // UI default changes so existing 120-unit caches remain reusable as -d120.
    if(solverVersion>=9&&pathDistance!=30){
        if(!std::isfinite(pathDistance)||pathDistance<=0)throw std::invalid_argument("Invalid path distance limit");
        char text[32];auto converted=std::to_chars(text,text+sizeof(text),pathDistance);distance="-d"+std::string(text,converted.ptr);
    }
    return hash+(level.empty()?"":"-level-"+level.substr(0,20))+"-"+c.key(solverVersion>=28)+(c.accurate?"-domains"+std::to_string(accurateVersion):"")+distance+"-solver"+std::to_string(solverVersion)+".fww.json";
}
bool profileRevisionMatches(std::string const& recorded,std::string const& measured,std::string const& current){
    return current.empty()||(measured.empty()?recorded:measured)==current;
}
std::string validate(Macro const& m) {
    if(m.first < 0 || m.last <= m.first || m.last > 1'000'000'000) return "Invalid recording boundaries";
    if(m.cbf&&m.version<4)return "CBF source requires macro format v4";
    auto validBoundary=[](RecordingBoundary const& b){
        return std::isfinite(b.time)&&std::abs(b.time*TPS-double(b.frame))<=.5&&
            std::isfinite(b.x)&&std::isfinite(b.y)&&std::isfinite(b.velocityY);
    };
    if(m.origin&&(!validBoundary(m.origin->state)||m.origin->state.frame!=m.first||
        !std::isfinite(m.origin->startX)||!std::isfinite(m.origin->startY)||!std::isfinite(m.origin->extraDelta)))return "Invalid recording origin";
    if(m.recordEnd&&(!validBoundary(*m.recordEnd)||m.recordEnd->frame<m.first||
        m.last!=std::max(m.first+1,m.recordEnd->frame)||
        (!m.inputs.empty()&&m.inputs.back().frame>=m.recordEnd->frame)))return "Invalid recording stop position";
    if(m.checkpoints.size()>50||(!m.checkpoints.empty()&&m.finished))return "Invalid recording checkpoint count";
    Frame prior=m.first-1;
    for(auto const& cp:m.checkpoints){
        if(!validBoundary(cp)||cp.frame<=prior||cp.frame>(m.recordEnd?m.recordEnd->frame:m.last))
            return "Invalid recording checkpoint boundary";
        prior=cp.frame;
    }
    Frame previous = m.first;
    InputPhase previousPhase=InputPhase::TickStart;
    double previousTime=-INFINITY;
    if(m.inputs.size() > 2'000'000) return "Too many inputs";
    for(auto const& e : m.inputs) {
        if(e.frame < previous || e.frame < m.first || e.frame >= m.last) return "Inputs must be ordered and inside the recording";
        if(e.button < 1 || e.button > 3 || !std::isfinite(e.x) || !std::isfinite(e.y)) return "Invalid input channel or position";
        if(e.phase<InputPhase::TickStart||e.phase>InputPhase::CommandEnd)return "Invalid native input phase";
        if(!std::isfinite(e.fraction)||e.fraction<0||e.fraction>=1||(e.fraction!=0&&(!m.cbf||m.version<4)))return "Invalid CBF frame fraction";
        if(m.version>=3&&!m.cbf&&e.frame==previous&&e.phase<previousPhase)return "Input phases run backwards within one tick";
        if(m.cbf&&inputTime(e)<previousTime)return "CBF input times run backwards";
        if(e.reference&&(!std::isfinite(e.reference->levelTime)||e.reference->levelTime<0||!std::isfinite(e.reference->velocityY)))return "Invalid input reference state";
        previous = e.frame;previousPhase=e.phase;
        previousTime=inputTime(e);
    }
    return {};
}
void upgradeLegacyRecording(Macro& m){
    // v1 confused a controller routing flag with the receiving player. Keep
    // the native routing bit for replay; repair only the identifiable hidden
    // P2 case (0,0), without guessing a genuine P2's location.
    for(auto& e:m.inputs){
        e.nativePlayer1=!e.player2;
        if(e.player2&&e.x==0&&e.y==0)e.player2=false;
    }
    // v1 captured the menu's initial release on resuming recording. This
    // migration is v1-only; real redundant releases in new recordings remain.
    if(!m.inputs.empty()){
        auto const& e=m.inputs.front();
        if(e.frame==m.first&&!e.down&&!m.initial[e.player2][e.button-1])m.inputs.erase(m.inputs.begin());
    }
}
Holding holdingBefore(Macro const& m, Frame frame,std::vector<double> const& centers) {
    auto held = m.initial;
    for(std::size_t i=0;i<m.inputs.size();++i) {
        auto const& e=m.inputs[i];
        if(inputTime(e,m.cbf)+(centers.empty()?0:centers.at(i)) >= frame) break;
        held[e.player2][e.button - 1] = e.down;
    }
    return held;
}
double inputTime(Input const& input,bool continuous){return double(input.frame)+(continuous?input.fraction:0.);}
std::vector<double> measurementCenters(std::vector<double> const& saved,std::optional<std::size_t> target){
    if(!target||saved.empty())return {};
    std::vector<double> result(saved.size(),0);result.at(*target)=saved.at(*target);return result;
}
std::vector<double> verifiedPrefixCenters(std::vector<double> const& saved,std::size_t current){
    if(saved.empty())return {};
    std::vector<double> result(saved.size(),0);
    for(std::size_t i=0;i<saved.size()&&i<=current;++i)result[i]=saved[i];
    return result;
}
std::vector<Bounds> intervals(Macro const& m, int radius,bool continuous,int solverVersion) {
    if(radius < 1 || radius > 120) throw std::invalid_argument("F must be 1..120");
    std::vector<Bounds> out;
    auto held = m.initial;
    for(std::size_t i = 0; i < m.inputs.size(); ++i) {
        auto const& e = m.inputs[i];
        Bounds b=referenceDomain(m,i,continuous,solverVersion);
        b.left=std::max(-double(radius),b.left);
        b.right=std::min(double(radius),b.right);
        b.lo = static_cast<int>(std::ceil(b.left));
        b.hi = static_cast<int>(std::floor(b.right));
        b.effective = solverVersion>=30 || e.down || held[e.player2][e.button - 1];
        held[e.player2][e.button - 1] = e.down;
        out.push_back(b);
    }
    return out;
}
std::optional<std::size_t> nextKind(Macro const& m, std::size_t i, bool down) {
    auto const& origin = m.inputs.at(i);
    for(++i; i < m.inputs.size(); ++i) {
        auto const& e = m.inputs[i];
        if(e.down == down && e.button == origin.button && e.player2 == origin.player2) return i;
    }
    return {};
}
Frame horizon(Macro const& m, std::size_t i) {
    if(m.inputs.at(i).down) {
        auto r = nextKind(m, i, false);
        if(!r) return m.last;
        auto c = nextKind(m, *r, true);
        return c ? m.inputs[*c].frame : m.last;
    }
    auto c = nextKind(m, i, true);
    return c ? m.inputs[*c].frame : m.last;
}
Frame earliestPartnerFrame(Macro const& macro,InputPair const& pair,std::vector<Bounds> const& bounds){
    return pair.second?macro.inputs.at(*pair.second).frame+bounds.at(*pair.second).lo:pair.until;
}
double horizonTime(Macro const& m,std::size_t i,bool continuous,double offset,std::vector<double> const& centers){
    auto next=nextKind(m,i,m.inputs[i].down?false:true);
    if(m.inputs[i].down&&next)next=nextKind(m,*next,true);
    return shiftedHorizon(next?inputTime(m.inputs[*next],continuous)+(centers.empty()?0:centers.at(*next)):double(m.last),offset,next.has_value());
}
Bounds referenceBounds(Bounds original,double center,int radius){
    if(!std::isfinite(center)||center<original.left||center>original.right)throw std::invalid_argument("CBF reference outside the input's legal interval");
    original.left=std::max(-double(radius),original.left-center);original.right=std::min(double(radius),original.right-center);
    original.lo=int(std::ceil(original.left));original.hi=int(std::floor(original.right));return original;
}
Bounds plannedReferenceBounds(Bounds original,double center,int radius){
    if(center!=0)return referenceBounds(original,center,radius);
    original.left=std::max(-double(radius),original.left);original.right=std::min(double(radius),original.right);
    original.lo=int(std::ceil(original.left));original.hi=int(std::floor(original.right));return original;
}
Bounds referenceDomain(Macro const& macro,std::size_t i,bool continuous,int solverVersion,std::vector<double> const& centers){
    auto const& input=macro.inputs.at(i);double t=inputTime(input,continuous);Bounds b;
    b.left=macro.first-t;b.right=(continuous?std::nextafter(double(macro.last),-INFINITY):double(macro.last-1))-t;
    if(solverVersion>=14&&solverVersion<30){
        if(i)b.left=std::max(b.left,inputTime(macro.inputs[i-1],continuous)+(solverVersion>=16&&!centers.empty()?centers.at(i-1):0)+1.-t);
        if(solverVersion>=15&&input.down&&i+1<macro.inputs.size()){
            // A delayed click may carry its immediate successor with it.
            // Reserve one full tick for that successor before the next event.
            b.right=std::min(b.right,(i+2<macro.inputs.size()?inputTime(macro.inputs[i+2],continuous)-2.:(continuous?std::nextafter(double(macro.last)-1.,-INFINITY):double(macro.last-2)))-t);
        }else if(i+1<macro.inputs.size())b.right=std::min(b.right,inputTime(macro.inputs[i+1],continuous)-1.-t);
    }else if(solverVersion<14){
    if(i){double midpoint=(inputTime(macro.inputs[i-1],continuous)+t)/2.;
        if(!continuous&&macro.inputs[i-1].phase>input.phase&&std::floor(midpoint)==midpoint)midpoint=std::nextafter(midpoint,INFINITY);
        b.left=std::max(b.left,midpoint-t);
    }
    if(i+1<macro.inputs.size())b.right=std::min(b.right,(inputTime(macro.inputs[i+1],continuous)-t)/2.);
    }
    b.lo=int(std::max(double(std::numeric_limits<int>::min()+1),std::ceil(b.left)));b.hi=int(std::min(double(std::numeric_limits<int>::max()-1),std::floor(b.right)));return b;
}
std::optional<int> CbfReferenceSearch::next(){
    while(distance<=std::max(std::abs(legal.lo),std::abs(legal.hi))){
        int candidate=static_cast<int>(negative?-distance:distance);
        if(negative)++distance;negative=!negative;
        if(candidate>=legal.lo&&candidate<=legal.hi)return candidate;
    }
    return {};
}
double shiftedHorizon(double original,double offset,bool hasSuccessor){
    return original+(hasSuccessor?std::min(0.,offset):0.);
}
double pairHorizon(Macro const& macro,InputPair const& pair,int y){
    return shiftedHorizon(pair.until,y,pair.third.has_value());
}
double settledTrialHorizon(double nominal,double required,Frame end,double phase){
    if(required<nominal)return nominal;
    double settled=std::floor(required-phase)+phase+1.;
    if(settled<=required)settled+=1.;
    return std::min(double(end),settled);
}
void addEndpointMarker(std::vector<ScheduledInput>& schedule,double until,std::size_t route,double phase){
    if(until-phase==std::floor(until-phase))return; // relative to this physics grid
    schedule.push_back({until,route,true});
    std::stable_sort(schedule.begin(),schedule.end(),[](auto const& a,auto const& b){return a.time==b.time?a.endpoint&&!b.endpoint:a.time<b.time;});
}
int releaseSearchOffset(int candidate){return candidate%2?-(candidate/2+1):candidate/2+1;}
bool failureBeforeInput(bool sent,double upper,double source,double trial){
    return !sent&&std::isfinite(upper)&&std::isfinite(source)&&std::isfinite(trial)&&upper<std::min(source,trial)-1e-9;
}
bool sameScheduleBefore(std::vector<ScheduledInput> const& a,std::vector<ScheduledInput> const& b,double until){
    std::size_t i=0,j=0;
    auto next=[&](auto const& schedule,std::size_t& cursor)->ScheduledInput const*{
        while(cursor<schedule.size()){auto const& event=schedule[cursor++];if(event.endpoint)continue;if(event.time>=until)return nullptr;return &event;}return nullptr;
    };
    for(;;){auto* left=next(a,i);auto* right=next(b,j);if(!left||!right)return left==right;if(left->index!=right->index||left->time!=right->time||left->phase!=right->phase)return false;}
}
namespace {
struct TimingAnchor {std::size_t index;double time;};
bool legalAnchor(Macro const& macro,double time){return time>=macro.first&&time<macro.last;}
bool legalAnchors(Macro const& macro,TimingAnchor first,std::optional<TimingAnchor> second){
    return legalAnchor(macro,first.time)&&(!second||(second->index>first.index&&second->time>=first.time&&legalAnchor(macro,second->time)));
}
void packInputs(std::vector<ScheduledInput>& inputs,TimingAnchor anchor,std::size_t first,std::size_t end){
    // The timestamps change; the indices stay in macro order. A packed
    // neighbour uses the destination anchor's native command phase.
    auto phase=inputs[anchor.index].phase;
    inputs[anchor.index].time=anchor.time;
    for(auto i=anchor.index;i>first&&inputs[i-1].time>anchor.time;--i){
        inputs[i-1].time=anchor.time;inputs[i-1].phase=phase;
    }
    for(auto i=anchor.index+1;i<end&&inputs[i].time<anchor.time;++i){
        inputs[i].time=anchor.time;inputs[i].phase=phase;
    }
}
std::vector<ScheduledInput> sourceSchedule(Macro const& m,bool continuous,std::vector<double> const& centers){
    std::vector<ScheduledInput> inputs;inputs.reserve(m.inputs.size());
    for(std::size_t i=0;i<m.inputs.size();++i)inputs.push_back({inputTime(m.inputs[i],continuous),i,false,m.inputs[i].phase});
    for(std::size_t i=0;i<centers.size();++i)if(centers[i]!=0){
        packInputs(inputs,{i,inputTime(m.inputs[i],continuous)+centers[i]},0,inputs.size());
    }
    return inputs;
}
void applyAnchors(std::vector<ScheduledInput>& inputs,TimingAnchor first,std::optional<TimingAnchor> second){
    packInputs(inputs,first,0,second?second->index:inputs.size());
    if(second)packInputs(inputs,*second,first.index+1,inputs.size());
}
void finishSchedule(std::vector<ScheduledInput>& inputs,Frame start,bool continuous){
    // Existing events at the destination can have a later native phase.
    // Execute subsequent events in that phase rather than sorting by phase.
    if(!continuous)for(std::size_t i=1;i<inputs.size();++i){
        if(inputs[i].time==inputs[i-1].time)inputs[i].phase=std::max(inputs[i].phase,inputs[i-1].phase);
    }
    auto first=std::lower_bound(inputs.begin(),inputs.end(),start,[](auto const& input,Frame frame){return input.time<frame;});
    inputs.erase(inputs.begin(),first);
}
std::optional<TimingAnchor> releaseAnchor(Macro const& m,std::size_t target,bool continuous,std::optional<double> offset,std::vector<ScheduledInput> const* basis=nullptr){
    if(m.inputs[target].down&&offset)if(auto release=nextKind(m,target,false)){
        double time=basis?basis->at(*release).time:inputTime(m.inputs[*release],continuous);
        return TimingAnchor{*release,time+*offset};
    }
    return {};
}
}
bool releaseSearchLegal(Macro const& m,std::size_t click,double clickOffset,int releaseOffset,std::vector<Bounds> const& bounds,bool continuous,std::vector<double> const& centers){
    auto release=nextKind(m,click,false);
    if(!m.inputs.at(click).down||!release||releaseOffset<bounds.at(*release).left||releaseOffset>bounds.at(*release).right)return false;
    return trialTimingLegal(m,click,clickOffset,false,continuous,centers,double(releaseOffset));
}
bool trialTimingLegal(Macro const& m,std::size_t target,double offset,bool linkedRelease,bool continuous,std::vector<double> const& centers,std::optional<double> releaseOffset){
    TimingAnchor first{target,inputTime(m.inputs.at(target),continuous)+(centers.empty()?0:centers.at(target))+offset};
    auto secondOffset=linkedRelease?std::optional(offset):releaseOffset;
    if(secondOffset&&m.inputs[target].down&&std::any_of(centers.begin(),centers.end(),[](double center){return center!=0;})){
        auto basis=sourceSchedule(m,continuous,centers);
        return legalAnchors(m,first,releaseAnchor(m,target,continuous,secondOffset,&basis));
    }
    return legalAnchors(m,first,releaseAnchor(m,target,continuous,secondOffset));
}
std::vector<ScheduledInput> trialSchedule(Macro const& m,Frame start,std::optional<std::size_t> target,double offset,bool linkedRelease,bool continuous,std::vector<double> const& centers,std::optional<double> releaseOffset){
    auto schedule=sourceSchedule(m,continuous,centers);
    if(target){
        TimingAnchor first{*target,inputTime(m.inputs.at(*target),continuous)+(centers.empty()?0:centers.at(*target))+offset};
        auto second=releaseAnchor(m,*target,continuous,linkedRelease?std::optional(offset):releaseOffset,&schedule);
        if(!legalAnchors(m,first,second))return {};
        applyAnchors(schedule,first,second);
    }
    finishSchedule(schedule,start,continuous);
    return schedule;
}
DispatchState inputDispatchState(double time,InputPhase recorded,Frame now,InputPhase phase,bool continuous){
    if(continuous)return time>=double(now)+1?DispatchState::Future:time<double(now)?DispatchState::Missed:DispatchState::Due;
    if(time>=now+1.-1e-9)return DispatchState::Future;
    if(time<now-1e-8)return DispatchState::Missed;
    return recorded>phase?DispatchState::Future:recorded<phase?DispatchState::Missed:DispatchState::Due;
}
bool pairTimingLegal(Macro const& m,InputPair const& pair,int x,int y){
    TimingAnchor first{pair.first,double(m.inputs.at(pair.first).frame+x)};
    auto second=pair.second?std::optional(TimingAnchor{*pair.second,double(m.inputs.at(*pair.second).frame+y)}):std::nullopt;
    return legalAnchors(m,first,second);
}
std::vector<ScheduledInput> pairSchedule(Macro const& m,Frame start,InputPair const& pair,int x,int y){
    if(!pairTimingLegal(m,pair,x,y))return {};
    auto schedule=sourceSchedule(m,false,{});
    TimingAnchor first{pair.first,double(m.inputs[pair.first].frame+x)};
    auto second=pair.second?std::optional(TimingAnchor{*pair.second,double(m.inputs[*pair.second].frame+y)}):std::nullopt;
    applyAnchors(schedule,first,second);
    finishSchedule(schedule,start,false);
    return schedule;
}
AccurateCalc accurateCalc(std::vector<int> const& r,int radius){
    if(radius<1||radius>120||r.size()!=std::size_t(2*radius+1))throw std::invalid_argument("Invalid accurate R dimensions");
    for(int n:r)if(n<0||n>2*radius+1)throw std::invalid_argument("Invalid accurate R count");
    AccurateCalc best;
    for(int l=0;l<int(r.size());++l){
        int height=2*radius+1;
        for(int end=l;end<int(r.size());++end){
            height=std::min(height,r[end]);if(!height)break;
            int width=end-l+1;
            // Compare (w+h)/(w*h) exactly. No floating point tie ambiguity.
            if(!best.f1||std::int64_t(width+height)*best.f1*best.f2<std::int64_t(best.f1+best.f2)*width*height)
                best={width,height,l-radius,end-radius};
        }
    }
    return best;
}
std::vector<InputPair> accuratePairs(Macro const& m,std::vector<Bounds> const& bounds,std::vector<Measurement> const& seed,int radius,Frame start){
    if(bounds.size()!=m.inputs.size()||seed.size()!=m.inputs.size())throw std::invalid_argument("Accurate seed size mismatch");
    std::vector<std::size_t> retained;
    for(std::size_t i=0;i<m.inputs.size();++i){
        if(!bounds[i].effective||m.inputs[i].frame+static_cast<Frame>(std::floor(bounds[i].left))<start)continue;
        auto const& result=seed[i];
        if(!result.complete)throw std::invalid_argument("Accurate filter requires all reachable fast inputs to be complete");
        if(result.ignored)continue;
        // Filter by actual +0 geometry, never presentation overrides.
        auto w=std::find_if(result.windows.begin(),result.windows.end(),[](auto const& w){return w.original;});
        if(w==result.windows.end())throw std::invalid_argument("Accurate seed has no original window");
        if(w->width<=radius)retained.push_back(i);
    }
    std::vector<InputPair> pairs;
    for(std::size_t i=0;i<retained.size();++i){
        InputPair p;p.first=retained[i];
        if(i+1<retained.size())p.second=retained[i+1];
        if(i+2<retained.size())p.third=retained[i+2];
        p.until=p.third?m.inputs[*p.third].frame:m.last;
        pairs.push_back(p);
    }
    return pairs;
}
void applyPairWidths(std::vector<Measurement>& results,PairMeasurement const& p,int radius){
    auto apply=[&](std::size_t i,int width){auto& m=results.at(i);m.accurateWidth=std::min(m.accurateWidth.value_or(2*radius+1),width);};
    apply(p.pair.first,p.value.f1);if(p.pair.second)apply(*p.pair.second,p.value.f2);
}
OptimizationChoice optimizationChoice(Macro const& macro,std::vector<Bounds> const& bounds,std::vector<Measurement> const& seed,int radius,std::size_t input){
    if(input>=macro.inputs.size()||bounds.size()!=macro.inputs.size()||seed.size()!=macro.inputs.size())throw std::invalid_argument("Invalid optimize selection dimensions");
    auto narrow=[&](std::size_t i)->std::optional<bool>{
        if(!bounds[i].effective)return false;
        auto const& row=seed[i];if(!row.complete)return {};
        if(row.ignored)return false;
        auto window=std::find_if(row.windows.begin(),row.windows.end(),[](auto const& w){return w.original;});
        if(window==row.windows.end())throw std::invalid_argument("Optimize fast seed has no original window");
        return window->width<=radius;
    };
    auto current=narrow(input);if(!current)return {OptimizationAction::NeedSeed,input};
    if(!*current){
        bool nearNarrow=false;std::optional<std::size_t> missing;
        for(std::size_t i=input+1;i<macro.inputs.size()&&i<=input+2;++i){
            auto value=narrow(i);if(value&&*value)nearNarrow=true;else if(!value&&!missing)missing=i;
        }
        if(!nearNarrow){if(missing)return {OptimizationAction::NeedSeed,*missing};return {OptimizationAction::Skip};}
    }
    int partners=0;
    for(std::size_t i=input+1;i<macro.inputs.size();++i){
        auto value=narrow(i);if(!value)return {OptimizationAction::NeedSeed,i};
        if(*value&&++partners==2)break;
    }
    return {OptimizationAction::Measure};
}
std::optional<InputPair> optimizationReadyPair(Macro const& macro,std::vector<Bounds> const& bounds,std::vector<Measurement> const& seed,int radius,std::size_t input){
    if(input>=macro.inputs.size()||bounds.size()!=macro.inputs.size()||seed.size()!=macro.inputs.size())throw std::invalid_argument("Invalid optimize input/seed dimensions");
    InputPair pair;pair.first=input;pair.until=macro.last;
    for(std::size_t i=input+1;i<macro.inputs.size();++i){
        if(!bounds[i].effective)continue; // Redundant releases have no finite independent window.
        auto const& result=seed[i];if(!result.complete)return {};
        if(result.ignored)continue;
        auto window=std::find_if(result.windows.begin(),result.windows.end(),[](auto const& w){return w.original;});
        if(window==result.windows.end())throw std::invalid_argument("Optimize fast seed has no original window");
        if(window->width>radius)continue;
        if(!pair.second)pair.second=i;
        else{pair.third=i;pair.until=macro.inputs[i].frame;break;}
    }
    return pair;
}
InputPair optimizationPair(Macro const& macro,std::vector<Bounds> const& bounds,std::vector<Measurement> const& seed,int radius,std::size_t input){
    auto pair=optimizationReadyPair(macro,bounds,seed,radius,input);
    if(!pair)throw std::invalid_argument("Optimize needs current fast data for subsequent inputs");return *pair;
}
int optimizationCenter(std::vector<int> const& r,int radius){
    auto best=accurateCalc(r,radius);if(!best.f1)throw std::invalid_argument("Optimize pair has no surviving interval");
    int low=best.left+(best.right-best.left)/2;
    int high=low+(best.f1%2==0);
    return r[low+radius]>r[high+radius]?low:high;
}
namespace {
void applyOptimizedSchedule(Macro& candidate,std::vector<ScheduledInput> const& schedule){
    bool changed=false;
    for(auto const& event:schedule){
        auto& input=candidate.inputs[event.index];
        changed|=input.frame!=event.time||input.phase!=event.phase;
        input.frame=static_cast<Frame>(event.time);input.phase=event.phase;
        if(changed)input.reference.reset();
    }
    if(changed){candidate.recordEnd.reset();candidate.checkpoints.clear();}
}
}
std::vector<FollowingShift> packedTimingChanges(Macro const& source,Macro const& candidate,std::size_t target,std::optional<std::size_t> release){
    std::vector<FollowingShift> shifts;
    for(std::size_t i=0;i<source.inputs.size();++i){
        if(i!=target&&i!=release&&source.inputs[i].frame!=candidate.inputs[i].frame)
            shifts.push_back({i,source.inputs[i].frame,candidate.inputs[i].frame});
    }
    return shifts;
}
Macro optimizationCandidate(Macro const& source,std::size_t input,int offset,int radius){
    auto bounds=intervals(source,radius);
    if(input>=source.inputs.size()||offset<bounds[input].lo||offset>bounds[input].hi)throw std::invalid_argument("Optimize offset is outside the original legal interval");
    auto candidate=source;
    applyOptimizedSchedule(candidate,trialSchedule(source,source.first,input,offset));
    if(auto error=validate(candidate);!error.empty())throw std::invalid_argument(error);
    return candidate;
}
Macro optimizationCommit(Macro candidate,OptimizationStep const& step){
    if(!candidate.optimization||candidate.optimization->steps.size()!=candidate.optimization->next||candidate.optimization->finished||candidate.optimization->next!=step.input||step.input>=candidate.inputs.size()||candidate.inputs[step.input].frame!=step.after||step.after-step.before!=step.offset)throw std::invalid_argument("Optimize commit does not match the pending input");
    auto& progress=*candidate.optimization;
    if(step.following){
        auto const& f=*step.following;
        if(progress.version<6||!candidate.inputs[step.input].down||step.offset<=0||f.input!=step.input+1||f.input>=candidate.inputs.size()||f.before<step.before||f.before>=f.after||f.after!=step.after+1||candidate.inputs[f.input].frame!=f.after)throw std::invalid_argument("Invalid optimize following-input shift");
    }
    for(auto const& shift:step.packed){
        if(progress.version<7||shift.input>=candidate.inputs.size()||shift.input==step.input||shift.after!=step.after||shift.before==shift.after||candidate.inputs[shift.input].frame!=shift.after)throw std::invalid_argument("Invalid optimize packed input");
    }
    if(step.skipped){
        if(progress.version<3||step.before!=step.after||step.offset||step.left||step.right||step.partner||step.third||!step.r.empty()||step.following||!step.packed.empty())throw std::invalid_argument("Invalid skipped optimize input");
    }else{
        auto best=accurateCalc(step.r,progress.radius);
        if(step.left!=best.left||step.right!=best.right||step.offset!=optimizationCenter(step.r,progress.radius))throw std::invalid_argument("Optimize commit does not match calc(R)'s midpoint");
    }
    if(auto error=validate(candidate);!error.empty())throw std::invalid_argument(error);
    progress.steps.push_back(step);++progress.next;progress.finished=progress.next==candidate.inputs.size();return candidate;
}
Macro optimizationSkip(Macro source){
    if(!source.optimization||source.optimization->next>=source.inputs.size())throw std::invalid_argument("No optimize input to skip");
    auto i=source.optimization->next;OptimizationStep step;step.input=i;step.before=step.after=source.inputs[i].frame;step.skipped=true;
    source.optimization->version=std::max(4,source.optimization->version);return optimizationCommit(std::move(source),step);
}
Bounds optimizationReferenceBounds(Macro const& macro,std::size_t input,int radius){
    if(radius<1||radius>120)throw std::invalid_argument("Optimize reference F must be 1..120");
    auto b=referenceDomain(macro,input,false);
    b.left=std::max(b.left,-2.*radius);b.right=std::min(b.right,2.*radius);
    b.lo=int(std::ceil(b.left));b.hi=int(std::floor(b.right));return b;
}
OptimizeReferenceSearch::OptimizeReferenceSearch(Bounds legal,int radius):m_legal(legal),m_radius(radius){
    if(radius<1||radius>120)throw std::invalid_argument("Optimize reference F must be 1..120");
}
std::optional<int> OptimizeReferenceSearch::next(){
    if(m_pending)return m_pending;
    while(m_cursor<=4*m_radius){
        int n=m_cursor++;int offset=!n?0:n%2?-(n+1)/2:n/2;
        if(offset>=m_legal.lo&&offset<=m_legal.hi)return m_pending=offset;
    }
    return {};
}
void OptimizeReferenceSearch::reject(){
    if(!m_pending)throw std::logic_error("No pending optimize reference candidate");
    m_pending.reset();
}
Macro optimizationRebase(Macro const& source,std::size_t input,int offset,bool linkedRelease){
    if(!source.optimization||input<source.optimization->next||input>=source.inputs.size())throw std::invalid_argument("Cannot rebase an already processed optimize input");
    auto const F=source.optimization->radius;auto legal=optimizationReferenceBounds(source,input,F);
    if(offset<legal.lo||offset>legal.hi)throw std::invalid_argument("Optimize reference is outside +/-2F or the recording");
    auto candidate=source;auto& progress=*candidate.optimization;
    OptimizationRebase rebase{input,progress.next,source.inputs[input].frame,source.inputs[input].frame+offset};
    if(linkedRelease){
        auto release=nextKind(source,input,false);
        if(!source.inputs[input].down||!release)throw std::invalid_argument("No corresponding release for optimize reference");
        auto bound=optimizationReferenceBounds(source,*release,F);
        if(offset<bound.lo||offset>bound.hi)throw std::invalid_argument("Linked release is outside optimize reference bounds");
        rebase.release=release;rebase.releaseBefore=source.inputs[*release].frame;rebase.releaseAfter=rebase.releaseBefore+offset;
    }
    if(!trialTimingLegal(source,input,offset,linkedRelease))throw std::invalid_argument("Optimize reference anchors would reverse input order");
    applyOptimizedSchedule(candidate,trialSchedule(source,source.first,input,offset,linkedRelease));
    rebase.packed=packedTimingChanges(source,candidate,input,rebase.release);
    if(auto error=validate(candidate);!error.empty())throw std::invalid_argument(error);
    progress.version=OptimizationVersion;progress.rebases.push_back(rebase);return candidate;
}
bool canResumeOptimization(Macro const& m,int radius,std::string const& level,std::string const& hash,double pathDistance){
    if(!m.optimization)return false;
    auto const& p=*m.optimization;
    return p.version==OptimizationVersion&&p.pathDistance==pathDistance&&p.radius==radius&&p.level==level&&p.workingHash==hash&&p.next<=m.inputs.size()&&p.steps.size()==p.next&&p.finished==(p.next==m.inputs.size());
}
std::size_t inputsBefore(Macro const& macro,Frame checkpoint){
    return std::lower_bound(macro.inputs.begin(),macro.inputs.end(),checkpoint,[](Input const& e,Frame f){return e.frame<f;})-macro.inputs.begin();
}
std::string optimizationPrefixKey(Macro const& macro,Frame checkpoint,std::string const& level){
    if(checkpoint<macro.first||checkpoint>=macro.last)throw std::invalid_argument("Optimize checkpoint is outside the recording");
    // References, names, end time and progress metadata do not change an
    // executed prefix. Same-frame events have NOT run at a pre-tick snapshot.
    std::ostringstream key;key<<level.size()<<':'<<level<<';'<<macro.version<<';'<<macro.first<<';'<<checkpoint<<';';
    for(auto const& player:macro.initial)for(bool held:player)key<<held;
    key<<';'<<bool(macro.initialButtons)<<';';
    if(macro.initialButtons)for(auto const& b:*macro.initialButtons){
        key<<b.jumpBuffered<<b.ringJump<<b.wasJumpBuffered<<b.wasRobotJump<<b.ringJump2<<b.holdingLeft<<b.holdingRight<<b.leftPressedFirst<<':'<<int(b.stateJumpBuffered)<<';';
    }
    for(std::size_t i=0,n=inputsBefore(macro,checkpoint);i<n;++i){
        auto const& e=macro.inputs[i];key<<std::setprecision(17)<<e.frame<<','<<e.fraction<<','<<int(e.phase)<<','<<e.down<<','<<e.button<<','<<e.player2<<','<<e.nativePlayer1<<';';
    }
    return key.str();
}
Macro duplicateMacroData(Macro const& source){auto copy=source;copy.name+=" (copy)";copy.optimization.reset();return copy;}
Macro renamedMacroData(Macro const& source,std::string name){
    auto begin=name.find_first_not_of(" \t\r\n"),end=name.find_last_not_of(" \t\r\n");
    if(begin==std::string::npos)throw std::invalid_argument("Enter a non-empty macro name");
    name=name.substr(begin,end-begin+1);
    auto characters=std::count_if(name.begin(),name.end(),[](unsigned char c){return (c&0xc0)!=0x80;});
    if(characters>80||std::any_of(name.begin(),name.end(),[](unsigned char c){return c<32||c==127;}))throw std::invalid_argument("Use a single-line macro name of at most 80 characters");
    auto copy=source;copy.name=std::move(name);return copy;
}
std::vector<int> accurateDomain(Measurement const& seed,Bounds const& bounds,int radius){
    if(radius<1||radius>120)throw std::invalid_argument("F must be 1..120");
    std::vector<int> mask(2*radius+1,0);
    if(!seed.complete||seed.ignored||!bounds.effective)return mask;
    if(!seed.outcomes.empty()&&seed.outcomes.size()!=mask.size())throw std::invalid_argument("Invalid fast seed outcomes");
    for(int f=bounds.lo;f<=bounds.hi;++f){
        bool inside=std::any_of(seed.windows.begin(),seed.windows.end(),[&](auto const& w){return f>=w.left&&f<=w.right;});
        if(inside&&(seed.outcomes.empty()||survives(seed.outcomes[f+radius])))mask[f+radius]=1;
    }
    return mask;
}
AccuratePlan::AccuratePlan(Bounds first,std::optional<Bounds> second,int radius,std::vector<int> xMask):m_first(first),m_second(second.value_or(Bounds{})),m_radius(radius),m_x(-radius),m_virtual(!second),m_xMask(std::move(xMask)),r(radius>=1&&radius<=120?2*radius+1:0,0){
    if(radius<1||radius>120)throw std::invalid_argument("F must be 1..120");
    if(!m_xMask.empty()&&m_xMask.size()!=r.size())throw std::invalid_argument("Invalid accurate fast mask size");
    for(int bit:m_xMask)if(bit!=0&&bit!=1)throw std::invalid_argument("Invalid accurate fast mask value");
}
char const* AccuratePlan::stage() const{
    return m_virtual?"virtual":m_stage==Stage::Search?"search":m_stage==Stage::Later?"later":"earlier";
}
void AccuratePlan::finishRow(){
    if(m_row.anchor)r[m_x+m_radius]=m_row.right-m_row.left+1;
    rows.push_back(std::move(m_row));m_row={};
    ++m_x;m_search=0;m_stage=Stage::Search;
}
std::optional<std::pair<int,int>> AccuratePlan::next(){
    if(m_pending)return m_pending;
    if(m_done)return {};
    while(m_x<=m_radius){
        if(m_x<m_first.lo||m_x>m_first.hi||(!m_xMask.empty()&&!m_xMask[m_x+m_radius])){++m_x;continue;}
        if(m_virtual)return m_pending=std::pair{m_x,0};
        if(m_row.outcomes.empty()){
            m_row.x=m_x;m_row.outcomes.assign(2*m_radius+1,Outside);
            for(int y=std::max(-m_radius,m_second.lo);y<=std::min(m_radius,m_second.hi);++y)m_row.outcomes[y+m_radius]=Unknown;
        }
        if(m_stage==Stage::Search){
            // The conditional window can move beyond c2's original fast
            // window. Search its full legal interval, 0,+1,-1,+2,-2,... .
            while(m_search<=2*m_radius){
                int n=m_search++;int y=n==0?0:n%2?(n+1)/2:-n/2;
                if(y>=m_second.lo&&y<=m_second.hi)return m_pending=std::pair{m_x,y};
            }
            finishRow();continue;
        }
        int anchor=*m_row.anchor;
        if(m_stage==Stage::Later){
            if(m_y>std::min({m_radius,m_second.hi,anchor+m_radius})){m_stage=Stage::Earlier;m_y=anchor-1;continue;}
        }else if(m_y<std::max({-m_radius,m_second.lo,anchor-m_radius})){finishRow();continue;}
        auto known=m_row.outcomes[m_y+m_radius];
        if(known==Unknown)return m_pending=std::pair{m_x,m_y};
        // A search probe may already be the first dead neighbour. Reuse it;
        // never replay/count the same y twice within one conditional row.
        m_pending=std::pair{m_x,m_y};accept(survives(known));
    }
    m_done=true;return {};
}
void AccuratePlan::accept(bool alive){
    if(!m_pending)throw std::logic_error("No pending accurate trial");
    int y=m_pending->second;
    m_pending.reset();
    if(m_virtual){if(alive)r[m_x+m_radius]=2*m_radius+1;++m_x;return;}
    m_row.outcomes[y+m_radius]=alive?Alive:Dead;
    if(m_stage==Stage::Search){
        if(alive){m_row.anchor=y;m_row.left=m_row.right=y;m_stage=Stage::Later;m_y=y+1;}
    }else if(m_stage==Stage::Later){
        if(alive){m_row.right=y;m_y=y+1;}
        else{m_stage=Stage::Earlier;m_y=*m_row.anchor-1;}
    }else{
        if(alive){m_row.left=y;m_y=y-1;}
        else finishRow();
    }
}
std::optional<bool> attemptOutcome(AttemptEvidence const& evidence,bool playerDead,double now,double until){
    // A collision observed during this attempt outranks a completion callback
    // in the same tick. A persistent hasCompletedLevel flag is not evidence.
    if(evidence.collision||playerDead||evidence.pathDiverged)return false;
    if(evidence.completion||now>=until)return true;
    return {};
}
std::vector<Window> segments(std::vector<int> const& data, Bounds const& b, int radius) {
    std::vector<Window> out;
    for(int f = b.lo; f <= b.hi;) {
        if(!survives(data.at(f + radius))) { ++f; continue; }
        int first = f;
        while(f <= b.hi && survives(data.at(f + radius))) ++f;
        int last = f - 1;
        out.push_back({double(first), double(last), double(last - first + 1), first == -radius, last == radius, first <= 0 && last >= 0});
    }
    return out;
}
std::string formatDecimal(double value,int decimals){
    int digits=std::clamp(decimals,0,2);double factor=digits==0?1.:digits==1?10.:100.;
    std::ostringstream out;out<<std::fixed<<std::setprecision(digits)<<std::round(value*factor)/factor;return out.str();
}
std::string format(Measurement const& m, bool cbf,bool showComparison,int decimals) {
    auto decimal=[&](double value){return formatDecimal(value,decimals);};
    if(showComparison&&m.releaseComparison){
        Measurement comparison;comparison.complete=true;comparison.ignored=m.releaseComparison->ignored;comparison.windows=m.releaseComparison->windows;
        return format(m,cbf,false,decimals)+";"+(comparison.ignored?">F":format(comparison,cbf,false,decimals));
    }
    if(!m.display.empty()) return m.display;
    if(m.ignored) return "ignored (>F)";
    if(!m.complete) return "pending";
    if(m.accurateWidth)return cbf?decimal(*m.accurateWidth):std::to_string(*m.accurateWidth);
    if(m.windows.empty()) return cbf?decimal(0):"0";
    std::ostringstream out;
    for(auto const& w : m.windows) {
        if(out.tellp() > 0) out << "+";
        if(w.openLeft || w.openRight) out << ">";
        if(cbf)out<<decimal(w.width);
        else out << static_cast<int>(std::llround(w.width));
    }
    return out.str();
}
std::string markerLabel(Measurement const& m,bool cbf,bool showComparison,int decimals){
    return m.customLabel.empty()?format(m,cbf,showComparison,decimals):m.customLabel;
}
bool validDisplay(std::string const& text){
    if(text.empty())return true;
    if(text.size()>80)return false;
    std::string s;for(char c:text)if(c!=' ')s+=c;
    if(s.empty())return false;
    int stars=0;
    for(std::size_t begin=0;begin<s.size();){
        auto end=s.find('+',begin);if(end==std::string::npos)end=s.size();
        auto term=s.substr(begin,end-begin);if(term.empty())return false;
        if(term.front()=='>')term.erase(0,1);
        if(!term.empty()&&term.back()=='*'){term.pop_back();if(++stars>1)return false;}
        if(term.empty()||term.find_first_not_of("0123456789.")!=std::string::npos)return false;
        char* parsed=nullptr;double value=std::strtod(term.c_str(),&parsed);
        if(parsed!=term.c_str()+term.size()||!std::isfinite(value)||value<0)return false;
        if(end==s.size())return true;
        begin=end+1;if(begin==s.size())return false;
    }
    return false;
}
std::optional<double> displayWidth(std::string const& text){
    if(text.empty()||!validDisplay(text))return {};
    std::string s;for(char c:text)if(c!=' ')s+=c;
    std::optional<double> first;
    for(std::size_t begin=0;begin<s.size();){
        auto end=s.find('+',begin);if(end==std::string::npos)end=s.size();
        auto term=s.substr(begin,end-begin);if(term.front()=='>')term.erase(0,1);
        bool star=term.back()=='*';if(star)term.pop_back();
        double width=std::strtod(term.c_str(),nullptr);if(!first)first=width;if(star)return width;
        begin=end+1;
    }
    return first;
}
WindowStyle windowStyle(double width){
    // Reference palette: red, orange, yellow, white, green, cyan, blue,
    // purple. The user's recording is the unchanged 5-6f reference pitch.
    static constexpr std::array<std::array<std::uint8_t,3>,8> colors{{
        {255,48,48},{255,196,0},{255,245,0},{255,255,255},
        {158,211,82},{0,184,240},{0,122,255},{180,92,255}
    }};
    static constexpr std::array<double,7> limits{1,2,3,4,6,8,11};
    static constexpr std::array<int,8> semitones{-12,-9,-6,-3,0,3,6,9};
    width=std::floor(width+.5);
    if(width==0)return {{255,40,150},std::pow(2.,-15./12.)};
    std::size_t bucket=0;
    while(bucket<limits.size()&&width>limits[bucket])++bucket;
    return {colors[bucket],std::pow(2.,semitones[bucket]/12.)};
}
std::optional<double> feedbackWidth(Measurement const& m){
    if(!m.complete)return {};
    if(auto width=displayWidth(m.display))return width;
    if(m.accurateWidth)return *m.accurateWidth;
    // An intentionally skipped >F result has no measured window width.
    if(m.ignored)return {};
    for(auto const& w:m.windows)if(w.original&&std::isfinite(w.width)&&w.width>=0)return w.width;
    return {};
}
std::size_t histogramBucket(double width){
    if(!std::isfinite(width)||width<0)throw std::invalid_argument("Invalid FW statistics value");
    // Round the actual measurement once; do not round to the decimal
    // display first (0.499 must stay in 0, rather than 0.5 becoming 1).
    double value=std::floor(width+.5);
    if(value<=4)return static_cast<std::size_t>(std::max(0.,value));
    if(value<=6)return 5;if(value<=8)return 6;if(value<=11)return 7;
    if(value<=16)return 8;return 9;
}
bool visibleMeasurement(Measurement const& m,int radius){
    if(!m.complete)return false;
    if(m.ignored){
        auto shown=displayWidth(m.display);
        return shown&&*shown<=radius;
    }
    std::optional<double> actual;
    if(m.accurateWidth)actual=*m.accurateWidth;
    else for(auto const& w:m.windows)if(w.original){actual=w.width;break;}
    if(!actual||!std::isfinite(*actual)||*actual<0||*actual>radius)return false;
    auto shown=displayWidth(m.display).value_or(*actual);
    return std::isfinite(shown)&&shown>=0&&shown<=radius;
}
WindowHistogram windowHistogram(std::vector<Measurement> const& results,int radius){
    WindowHistogram counts{};
    for(auto const& m:results){
        if(!visibleMeasurement(m,radius))continue;
        auto width=feedbackWidth(m);
        if(width&&std::isfinite(*width)&&*width>=0)++counts[histogramBucket(*width)];
    }
    return counts;
}
std::optional<std::size_t> ReplayStatistics::visit(std::size_t index,std::vector<Measurement> const& results,int radius){
    if(index>=m_seen.size()||index>=results.size()||m_seen[index])return {};
    m_seen[index]=true;
    auto const& m=results[index];if(!visibleMeasurement(m,radius))return {};
    // Keep the raw-width rounding used by windowHistogram, including CBF
    // values immediately below .5. Markers/audio use this same raw value.
    auto width=feedbackWidth(m);
    if(!width)return {};
    auto bucket=histogramBucket(*width);++counts[bucket];return bucket;
}
char const* histogramLabel(std::size_t bucket){
    static constexpr std::array labels{"0","1","2","3","4","5-6","7-8","9-11","12-16","17+"};
    return labels.at(bucket);
}
std::string histogramLabel(std::size_t bucket,int radius){
    static constexpr std::array<int,10> lo{0,1,2,3,4,5,7,9,12,17};
    static constexpr std::array<int,10> hi{0,1,2,3,4,6,8,11,16,120};
    auto left=lo.at(bucket),right=std::min(hi.at(bucket),radius);
    if(left>right)return "";
    return left==right?std::to_string(left):std::to_string(left)+"-"+std::to_string(right);
}
std::array<std::uint8_t,3> histogramColor(std::size_t bucket){
    if(bucket==0)return {255,40,150};
    static constexpr std::array<double,10> widths{0,1,2,3,4,5,7,9,12,17};
    return windowStyle(widths.at(bucket)).color;
}
IntegerPlan::IntegerPlan(Bounds b, int r, bool swa) : m_bounds(b), m_radius(r), m_swa(swa), outcomes(2*r+1, Outside) {
    for(int f = b.lo; f <= b.hi; ++f) outcomes[f+r] = Unknown;
    outcomes[r] = Alive;
}
std::optional<int> IntegerPlan::next() {
    if(m_pending) return m_pending;
    if(m_done) return {};
    if(!m_swa) {
        for(int f = m_bounds.lo; f <= m_bounds.hi; ++f)
            if(outcomes[f+m_radius] == Unknown) return m_pending = f;
        m_done = true; return {};
    }
    // Full +/-F probes only: a neighbour-clipped bound is not an F endpoint.
    m_endpoint = false;
    if(m_stage == 0) { ++m_stage; if(m_bounds.lo == -m_radius) { m_endpoint=true; return m_pending = -m_radius; } }
    if(m_stage == 1) { ++m_stage; if(m_bounds.hi == m_radius) { m_endpoint=true; return m_pending = m_radius; } }
    if(m_stage == 2) {
        while(m_cursor <= m_bounds.hi && outcomes[m_cursor+m_radius] != Unknown) ++m_cursor;
        if(m_cursor <= m_bounds.hi) return m_pending = m_cursor;
        m_stage = 3; m_cursor = -1;
    }
    if(m_stage == 3) {
        while(m_cursor >= m_bounds.lo && outcomes[m_cursor+m_radius] != Unknown) --m_cursor;
        if(m_cursor >= m_bounds.lo) return m_pending = m_cursor;
    }
    m_done = true;
    return {};
}
void IntegerPlan::accept(bool alive) {
    if(!m_pending) throw std::logic_error("No pending offset");
    int f = *m_pending; m_pending.reset();
    outcomes[f+m_radius] = alive ? Alive : Dead;
    if(!m_swa) return;
    if(alive && std::abs(f) == m_radius) { m_done = true; m_wide = true; return; }
    if(m_endpoint) return;
    if(!alive && m_stage == 2 && f > 0) {
        for(int j=f+1;j<=m_bounds.hi;++j) if(outcomes[j+m_radius]==Unknown) outcomes[j+m_radius]=InferredDead;
        m_stage=3; m_cursor=-1;
    } else if(!alive && m_stage == 3 && f < 0) {
        for(int j=f-1;j>=m_bounds.lo;--j) if(outcomes[j+m_radius]==Unknown) outcomes[j+m_radius]=InferredDead;
        m_done=true;
    }
}
bool Recorder::enter(Frame frame) {
    if(frame < macro.first) return false;
    if(m_cursor && frame == *m_cursor) return false;
    Frame begin = m_cursor && frame > *m_cursor ? *m_cursor + 1 : frame;
    auto& v=macro.inputs;
    auto first=std::lower_bound(v.begin(),v.end(),begin,[](Input const& e,Frame t){return e.frame<t;});
    auto last=std::upper_bound(first,v.end(),frame,[](Frame t,Input const& e){return t<e.frame;});
    bool changed=first!=last;
    v.erase(first,last); m_cursor=frame;
    macro.last=std::max(macro.last,frame+1);
    macro.finished=false;
    return changed;
}
void Recorder::settle(Frame exclusive){
    if(!m_cursor||exclusive<=macro.first||exclusive-1<*m_cursor)return;
    enter(exclusive-1);
}
void Recorder::add(Input const& e) {
    enter(e.frame);
    auto at=std::upper_bound(macro.inputs.begin(),macro.inputs.end(),e.frame,[](Frame t,Input const& i){return t<i.frame;});
    macro.inputs.insert(at,e);
}
void Recorder::finish(Frame exclusive, bool completed) {
    macro.last=std::max(macro.first+1,exclusive);
    std::erase_if(macro.inputs,[&](Input const& e){return e.frame>=macro.last;});
    macro.finished=completed;
}
ContinuousPlan::ContinuousPlan(Bounds b,int r,int steps):m_bounds(b),m_radius(r),m_bisectionSteps(steps),m_dead{b.left,b.right},outcomes(2*r+1,Outside){
    if(!validCbfBisectionSteps(steps))throw std::invalid_argument("CBF bisection steps must be between 10 and 20");
    for(int f=b.lo;f<=b.hi;++f)outcomes[f+r]=Unknown;
    outcomes[r]=Alive;
}
std::optional<double> ContinuousPlan::next(){
    if(m_pending)return m_pending;
    if(m_done)return {};
    while(m_stage<2){
        m_side=m_stage++;m_endpoint=true;
        double bound=m_side==0?m_bounds.left:m_bounds.right;
        if(std::abs(bound)<1e-12){m_endpointTested[m_side]=true;m_endpointAlive[m_side]=true;m_edges[m_side]=0;continue;}
        return m_pending=bound;
    }
    m_endpoint=false;
    while(m_stage<4){
        m_side=m_stage-2;
        if(m_endpointAlive[m_side]){++m_stage;m_iterations=0;continue;}
        if(m_iterations==m_bisectionSteps){m_edges[m_side]=(m_alive[m_side]+m_dead[m_side])/2;++m_stage;m_iterations=0;continue;}
        return m_pending=(m_alive[m_side]+m_dead[m_side])/2;
    }
    m_done=true;
    for(int f=m_bounds.lo;f<=m_bounds.hi;++f)if(outcomes[f+m_radius]==Unknown)
        outcomes[f+m_radius]=f>=m_edges[0]&&f<=m_edges[1]?InferredAlive:InferredDead;
    return {};
}
void ContinuousPlan::accept(bool alive){
    if(!m_pending)throw std::logic_error("No pending continuous offset");
    double f=*m_pending;m_pending.reset();
    auto integer=static_cast<int>(std::llround(f));
    if(std::abs(f-integer)<1e-9&&integer>=m_bounds.lo&&integer<=m_bounds.hi)outcomes[integer+m_radius]=alive?Alive:Dead;
    if(m_endpoint){
        m_endpointTested[m_side]=true;
        if(alive&&std::abs(std::abs(f)-m_radius)<1e-9){m_wide=true;m_done=true;return;}
        m_endpointAlive[m_side]=alive;
        if(alive)m_edges[m_side]=f;
        return;
    }
    if(alive)m_alive[m_side]=f;else m_dead[m_side]=f;
    ++m_iterations;
}
Window ContinuousPlan::window() const{return {m_edges[0],m_edges[1],std::max(0.,m_edges[1]-m_edges[0]),false,false,true};}
} // namespace fwc
