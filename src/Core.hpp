#pragma once
#include <array>
#include <algorithm>
#include <map>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <utility>
#include <stdexcept>

namespace fwc {
using Frame = std::int64_t;
constexpr double TPS = 240.;
constexpr double DefaultPathDistance = 120.;
constexpr double EndpointDistanceFloor = 15.;
inline constexpr char EndpointDistancePolicy[] = "max(15, abs(world-y-per-240hz-tick)*(F+1)); center distance per active player";
constexpr int SolverVersion = 32;
constexpr int OptimizationVersion = 8;
constexpr int CbfBisectionSteps = 16;
constexpr bool validCbfBisectionSteps(int steps){return steps>=10&&steps<=20;}
constexpr int cbfBisectionStepsForSolver(int solver){return solver>=28?CbfBisectionSteps:solver>=24?12:solver>=23?16:10;}
using Holding = std::array<std::array<bool, 3>, 2>;
enum class InputPhase {TickStart,CommandStart,Queue,QueueEnd,CommandEnd};
char const* phaseName(InputPhase);
struct ButtonState {
    bool jumpBuffered=false,ringJump=false,wasJumpBuffered=false,wasRobotJump=false,ringJump2=false;
    bool holdingLeft=false,holdingRight=false,leftPressedFirst=false;
    std::uint8_t stateJumpBuffered=0;
    bool operator==(ButtonState const&) const = default;
};
struct InputReference {
    double levelTime=0,velocityY=0;
    bool operator==(InputReference const&) const = default;
};
struct Input {
    Frame frame = 0;
    bool down = false, player2 = false;
    int button = 1;
    float x = 0, y = 0;
    bool nativePlayer1 = true;
    InputPhase phase=InputPhase::TickStart;
    std::optional<InputReference> reference;
    double fraction=0; // v4 CBF source: [0,1) of this 240 Hz tick
};
struct FollowingShift {
    std::size_t input=0;
    Frame before=0,after=0;
    bool operator==(FollowingShift const&) const = default;
};
struct OptimizationStep {
    std::size_t input=0;
    Frame before=0,after=0;
    std::optional<std::size_t> partner,third;
    std::vector<int> r;
    int left=0,right=0,offset=0;
    bool skipped=false;
    std::optional<FollowingShift> following;
    std::vector<FollowingShift> packed;
    bool operator==(OptimizationStep const&) const = default;
};
struct OptimizationRebase {
    std::size_t input=0,frontier=0;
    Frame before=0,after=0;
    std::optional<std::size_t> release;
    Frame releaseBefore=0,releaseAfter=0;
    std::optional<FollowingShift> following;
    std::vector<FollowingShift> packed;
    bool operator==(OptimizationRebase const&) const = default;
};
struct OptimizationProgress {
    int version=OptimizationVersion,radius=10;
    std::string level,sourceHash,workingHash;
    std::size_t next=0;
    bool finished=false;
    std::vector<OptimizationStep> steps;
    double pathDistance=DefaultPathDistance;
    std::vector<OptimizationRebase> rebases;
    bool operator==(OptimizationProgress const&) const = default;
};
struct RecordingBoundary {
    Frame frame=0;
    double time=0;
    float x=0,y=0;
    double velocityY=0;
};
struct LevelSeeds {
    std::uint64_t random,record,replay;
    bool operator==(LevelSeeds const&) const = default;
};
struct TriggerDraw {
    Frame frame;
    std::uint64_t seed;
    bool operator==(TriggerDraw const&) const = default;
};
using TriggerTape=std::map<int,std::vector<TriggerDraw>>;
using TriggerCursor=std::map<int,std::size_t>;
// A selector may be visited repeatedly, even twice in one physics tick.
// A new trial can reach the same selector earlier or later than the recording.
inline std::optional<std::uint64_t> nextDraw(TriggerTape const& tape,TriggerCursor& cursor,int object){
    auto row=tape.find(object);
    if(row==tape.end())return {};
    auto& pos=cursor[object];
    if(pos>=row->second.size())return {};
    return row->second[pos++].seed;
}
inline TriggerCursor drawsBefore(TriggerTape const& tape,Frame start){
    TriggerCursor cursor;
    for(auto const& [index,draws]:tape){
        auto next=std::lower_bound(draws.begin(),draws.end(),start,[](auto const& draw,Frame f){return draw.frame<f;});
        if(next!=draws.begin())cursor[index]=std::size_t(next-draws.begin());
    }
    return cursor;
}
inline void truncateDraws(TriggerTape& tape,TriggerCursor const& cursor){
    std::erase_if(tape,[&](auto const& row){return !cursor.contains(row.first)||!cursor.at(row.first);});
    for(auto& [index,draws]:tape)draws.resize(std::min(draws.size(),cursor.at(index)));
}
struct RecordingOrigin {
    enum class Kind {Level, StartPos, Checkpoint};
    Kind kind=Kind::Level;
    RecordingBoundary state;
    float startX=0,startY=0;
    std::uint64_t seed=0;
    double extraDelta=0;
    std::optional<LevelSeeds> levelSeeds;
};
struct Macro {
    std::string name, level;
    Frame first = 0, last = 0; // last is an exclusive recorded boundary
    Holding initial{};
    bool finished = false;
    std::vector<Input> inputs;
    int version=3;
    std::optional<std::array<ButtonState,2>> initialButtons;
    std::optional<OptimizationProgress> optimization;
    bool cbf=false;
    std::optional<RecordingOrigin> origin;
    TriggerTape draws;
    std::optional<RecordingBoundary> recordEnd;
    // Native checkpoints contain scene pointers. Rebuild them by replaying
    // the recorded prefix and verifying each boundary before placement.
    std::vector<RecordingBoundary> checkpoints;
};
// Out-of-range, untested, observed death/alive, SWA-inferred death/alive.
enum Outcome : int { Outside = -2, Unknown = -1, Dead = 0, Alive = 1, InferredDead = 2, InferredAlive = 3 };
inline bool survives(int value) { return value == Alive || value == InferredAlive; }
struct Bounds { double left = 0, right = 0; int lo = 0, hi = 0; bool effective = true; };
struct Window {
    double left = 0, right = 0, width = 0;
    bool openLeft = false, openRight = false, original = false;
};
struct ReleaseComparison {
    bool ignored=false;
    std::vector<int> outcomes;
    std::vector<Window> windows;
};
struct Measurement {
    std::size_t index = 0;
    bool complete = false, ignored = false;
    std::vector<int> outcomes;
    std::vector<Window> windows;
    std::string display; // presentation only; never used by the solver
    bool hasPosition = false;
    float x = 0, y = 0;
    std::optional<int> accurateWidth;
    double referenceOffset=0; // CBF measurement alignment, never edits the macro
    std::optional<ReleaseComparison> releaseComparison;
    std::string customLabel; // optional marker text; never changes numeric feedback or measurement
};
struct Config {
    int radius = 10;
    bool swa = true, cbf = false;
    bool accurate = false;
    bool optimize = false;
    bool compareRelease = false;
    bool freshCbf = false;
    int bisectionSteps = CbfBisectionSteps;
    bool operator==(Config const&) const = default;
    std::string key(bool includePrecision=true) const;
    bool wholeFrames() const {return !cbf&&!accurate&&!optimize;}
    std::string mode() const {return optimize?"optimize":accurate?"accurate":cbf?"cbf fast":"fast";}
};
struct AccurateCalc {
    int f1=0,f2=0,left=0,right=0;
    bool operator==(AccurateCalc const&) const = default;
};
struct InputPair {
    std::size_t first=0;
    std::optional<std::size_t> second,third;
    Frame until=0;
    bool operator==(InputPair const&) const = default;
};
struct PairMeasurement {
    InputPair pair;
    std::vector<int> r;
    AccurateCalc value;
    std::string sourceRun;
    std::vector<int> xMask,yMask;
    bool baselineVerified=false;
    struct Row {
        int x=0;
        std::optional<int> anchor;
        int left=0,right=-1;
        std::vector<int> outcomes;
        bool operator==(Row const&) const = default;
    };
    std::vector<Row> rows;
};
std::vector<int> accurateDomain(Measurement const&,Bounds const&,int radius);
AccurateCalc accurateCalc(std::vector<int> const& r,int radius);
std::vector<InputPair> accuratePairs(Macro const&,std::vector<Bounds> const&,std::vector<Measurement> const&,int radius,Frame start);
InputPair optimizationPair(Macro const&,std::vector<Bounds> const&,std::vector<Measurement> const&,int radius,std::size_t input);
std::optional<InputPair> optimizationReadyPair(Macro const&,std::vector<Bounds> const&,std::vector<Measurement> const&,int radius,std::size_t input);
int optimizationCenter(std::vector<int> const&,int radius);
Macro optimizationCandidate(Macro const&,std::size_t input,int offset,int radius);
std::vector<FollowingShift> packedTimingChanges(Macro const& source,Macro const& candidate,std::size_t target,std::optional<std::size_t> release={});
Macro optimizationCommit(Macro,OptimizationStep const&);
Bounds optimizationReferenceBounds(Macro const&,std::size_t,int radius);
Macro optimizationRebase(Macro const&,std::size_t,int offset,bool linkedRelease);
class OptimizeReferenceSearch {
    Bounds m_legal;int m_radius,m_cursor=0;std::optional<int> m_pending;
public:
    OptimizeReferenceSearch(Bounds legal,int radius);
    std::optional<int> next();
    void reject();
};
bool canResumeOptimization(Macro const&,int radius,std::string const& level,std::string const& hash,double pathDistance=DefaultPathDistance);
std::string optimizationPrefixKey(Macro const&,Frame checkpoint,std::string const& measuredLevel);
std::size_t inputsBefore(Macro const&,Frame checkpoint);
Macro duplicateMacroData(Macro const&);
Macro renamedMacroData(Macro const&,std::string name);
inline constexpr char OptimizationPolicy[]="narrow-or-last-two-wide/local-pair";
enum class OptimizationAction {NeedSeed,Skip,Measure};
struct OptimizationChoice {OptimizationAction action;std::size_t seed=0;};
OptimizationChoice optimizationChoice(Macro const&,std::vector<Bounds> const&,std::vector<Measurement> const&,int radius,std::size_t input);
Macro optimizationSkip(Macro);
void applyPairWidths(std::vector<Measurement>&,PairMeasurement const&,int radius);
class AccuratePlan {
    enum class Stage {Search,Later,Earlier};
    Bounds m_first,m_second;
    int m_radius,m_x,m_y=0,m_search=0;
    bool m_virtual,m_done=false;
    Stage m_stage=Stage::Search;
    std::vector<int> m_xMask;
    PairMeasurement::Row m_row;
    std::optional<std::pair<int,int>> m_pending;
    void finishRow();
public:
    std::vector<int> r;
    std::vector<PairMeasurement::Row> rows;
    AccuratePlan(Bounds first,std::optional<Bounds> second,int radius,std::vector<int> xMask={});
    std::optional<std::pair<int,int>> next();
    void accept(bool alive);
    char const* stage() const;
};
std::string profileFileName(std::string const& macroHash,Config const&,std::string const& measuredLevel,int accurateVersion=4,int solverVersion=SolverVersion,double pathDistance=DefaultPathDistance);
bool profileRevisionMatches(std::string const& recordedLevel,std::string const& measuredLevel,std::string const& currentLevel);
std::string validate(Macro const& macro);
void upgradeLegacyRecording(Macro&);
Holding holdingBefore(Macro const&, Frame frame,std::vector<double> const& centers={});
double inputTime(Input const&,bool continuous=true);
std::vector<double> measurementCenters(std::vector<double> const&,std::optional<std::size_t> target={});
std::vector<double> verifiedPrefixCenters(std::vector<double> const&,std::size_t current);
std::vector<Bounds> intervals(Macro const&, int radius,bool continuous=false,int solverVersion=SolverVersion);
std::optional<std::size_t> nextKind(Macro const&, std::size_t from, bool down);
Frame horizon(Macro const&, std::size_t index);
Frame earliestPartnerFrame(Macro const&,InputPair const&,std::vector<Bounds> const&);
double horizonTime(Macro const&,std::size_t index,bool continuous,double offset=0,std::vector<double> const& centers={});
Bounds referenceBounds(Bounds original,double center,int radius);
// A zero reference is also the not-yet-measured sentinel. Keep its clipped
// domain even when +0 is illegal; resolve it only when this input is reached.
Bounds plannedReferenceBounds(Bounds original,double center,int radius);
Bounds referenceDomain(Macro const&,std::size_t,bool continuous,int solverVersion=SolverVersion,std::vector<double> const& centers={});
class CbfReferenceSearch {
    Bounds legal;Frame distance=1;bool negative=false;
public:
    explicit CbfReferenceSearch(Bounds bounds):legal(bounds){}
    std::optional<int> next();
};
double shiftedHorizon(double original,double offset,bool hasSuccessor=true);
double pairHorizon(Macro const&,InputPair const&,int y);
struct ScheduledInput {double time=0;std::size_t index=0;bool endpoint=false;InputPhase phase=InputPhase::TickStart;};
double settledTrialHorizon(double nominal,double required,Frame end,double phase=0);
void addEndpointMarker(std::vector<ScheduledInput>&,double horizon,std::size_t route,double phase=0);
enum class DispatchState {Future,Due,Missed};
DispatchState inputDispatchState(double time,InputPhase recorded,Frame now,InputPhase phase,bool continuous=false);
std::vector<ScheduledInput> pairSchedule(Macro const&,Frame start,InputPair const&,int x,int y);
bool pairTimingLegal(Macro const&,InputPair const&,int x,int y);
std::vector<ScheduledInput> trialSchedule(Macro const&,Frame start,std::optional<std::size_t> target={},double offset=0,bool linkedRelease=false,bool continuous=false,std::vector<double> const& centers={},std::optional<double> releaseOffset={});
int releaseSearchOffset(int candidate);
bool releaseSearchLegal(Macro const&,std::size_t click,double clickOffset,int releaseOffset,std::vector<Bounds> const&,bool continuous=false,std::vector<double> const& centers={});
bool trialTimingLegal(Macro const&,std::size_t target,double offset,bool linkedRelease=false,bool continuous=false,std::vector<double> const& centers={},std::optional<double> releaseOffset={});
struct AttemptEvidence {
    bool collision=false,completion=false,targetDispatched=false,partnerDispatched=false,pathDiverged=false;
};
bool failureBeforeInput(bool targetDispatched,double failureUpperBound,double sourceTime,double trialTime);
bool sameScheduleBefore(std::vector<ScheduledInput> const&,std::vector<ScheduledInput> const&,double until);
std::optional<bool> attemptOutcome(AttemptEvidence const&,bool playerDead,double now,double until);
std::vector<Window> segments(std::vector<int> const&, Bounds const&, int radius);
std::string format(Measurement const&, bool cbf,bool showComparison=false,int decimals=1);
std::string formatDecimal(double,int decimals=2);
std::string markerLabel(Measurement const&,bool cbf,bool showComparison=false,int decimals=1);
bool validDisplay(std::string const&);
std::optional<double> displayWidth(std::string const&);
struct WindowStyle {
    std::array<std::uint8_t,3> color;
    double pitch = 1.;
};
WindowStyle windowStyle(double width);
std::optional<double> feedbackWidth(Measurement const&);
constexpr std::size_t HistogramSize=10;
using WindowHistogram=std::array<std::size_t,HistogramSize>;
struct ReplayStatisticsSnapshot {Config config;WindowHistogram counts;};
class ReplayStatistics {
    std::vector<bool> m_seen;
public:
    WindowHistogram counts{};
    void reset(std::size_t size){m_seen.assign(size,false);counts={};}
    bool reached(std::size_t index) const {return index<m_seen.size()&&m_seen[index];}
    std::optional<std::size_t> visit(std::size_t index,std::vector<Measurement> const&,int radius);
    ReplayStatisticsSnapshot snapshot(Config const& config) const{return {config,counts};}
};
std::size_t histogramBucket(double width);
bool visibleMeasurement(Measurement const&,int radius);
WindowHistogram windowHistogram(std::vector<Measurement> const&,int radius=120);
char const* histogramLabel(std::size_t bucket);
std::string histogramLabel(std::size_t bucket,int radius);
std::array<std::uint8_t,3> histogramColor(std::size_t bucket);

// Independent oracle driver: callers execute one offset and return survival.
// +0 must be checked by the caller before a plan is accepted.
class IntegerPlan {
    Bounds m_bounds;
    int m_radius;
    bool m_swa, m_done = false, m_wide = false, m_endpoint = false;
    int m_stage = 0, m_cursor = 1;
    std::optional<int> m_pending;
public:
    std::vector<int> outcomes;
    IntegerPlan(Bounds bounds, int radius, bool swa);
    std::optional<int> next();
    void accept(bool alive);
    bool wide() const { return m_wide; }
};

class Recorder {
    std::optional<Frame> m_cursor;
public:
    Macro macro;
    bool enter(Frame); // erase old events reached in this traversal, once per frame
    void settle(Frame exclusive); // cover every physics tick of a native multi-step update
    void rewind() { m_cursor.reset(); }
    void add(Input const&);
    void finish(Frame exclusive, bool completed);
};

struct ContinuousProgress {
    bool endpoint=false,done=false,wide=false;
    int side=0,iterations=0;
    std::array<double,2> alive{},dead{},edges{};
    std::array<bool,2> endpointTested{},endpointAlive{};
    std::optional<double> pending;
};
class ContinuousPlan {
    Bounds m_bounds;
    int m_radius, m_stage=0, m_side=0, m_iterations=0, m_bisectionSteps;
    bool m_endpoint=false, m_done=false, m_wide=false;
    std::array<bool,2> m_endpointAlive{};
    std::array<bool,2> m_endpointTested{};
    std::array<double,2> m_alive{},m_dead{},m_edges{};
    std::optional<double> m_pending;
public:
    std::vector<int> outcomes;
    ContinuousPlan(Bounds,int radius,int bisectionSteps=CbfBisectionSteps);
    std::optional<double> next();
    void accept(bool);
    bool wide() const{return m_wide;}
    bool endpointsComplete() const{return m_endpointTested[0]&&m_endpointTested[1];}
    Window window() const;
    ContinuousProgress progress() const{return {m_endpoint,m_done,m_wide,m_side,m_iterations,m_alive,m_dead,m_edges,m_endpointTested,m_endpointAlive,m_pending};}
};
} // namespace fwc
