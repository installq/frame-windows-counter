#pragma once
#include "Storage.hpp"
#include "SceneSession.hpp"
#include "TrialItems.hpp"
#include "TrialLayer.hpp"
#include "RecoveryBudget.hpp"
#include "CheckpointInput.hpp"
#include "AsyncSave.hpp"
#include "TrialMotion.hpp"
#include "PlayerCollections.hpp"
#include "CompletionGate.hpp"
#include "ReferencePath.hpp"
#include "CbfRecording.hpp"
#include "CbfCheckpointGate.hpp"
#include "TrialIntegrity.hpp"
#include "DashSprites.hpp"
#include "Alignment.hpp"
#include "PhysicsBypass.hpp"
#include "MacroPolicy.hpp"
#include "ReplayFeedback.hpp"
#include <deque>
#include <memory>
#include <map>
#include <future>
#include <set>
#include <limits>
#include <fstream>

namespace fwc {
std::string measurementMode();
void setMeasurementMode(std::string const&);
int measurementRadius();
void setMeasurementRadius(int);
bool showWideWindows();
Config measurementConfig();
class Engine : public SceneSession<PlayLayer> {
public:
    static Engine& get();
    Macro macro;
    Profile profile;
    fs::path selected;
    std::string status = "Choose or record a native macro";
    bool running = false, recording = false, replaying = false, debug = false, injecting = false;
    void randomTrigger(GJBaseGameLayer*,GameObject*);
    bool clocked() const {return running||recording||replaying;}
    bool skipRendering() const {
        if(!running||replaying||debug)return false;
        if(!geode::Mod::get()->getSettingValue<bool>("skip-run-rendering"))return false;
        auto* live=currentLayer();
        return live&&PlayLayer::get()==live&&!live->m_isPaused&&live->getParent();
    }
    void flushVisuals(){if(m_visualsDirty&&!skipRendering()){m_visualsDirty=false;refreshMarkers();updateStatus();}}
    bool cbfInput() const {return (running||replaying)&&m_cbfEnabled;}
    bool cbfRecording() const{return recording&&m_cbfEnabled;}
    void enforceInputMode();
    void beforeCbfRecordingFrame(){if(cbfRecording())m_cbfRecording.beginFrame(frame());}
    bool acceptCbfButton(bool down,int button,bool player1);
    void dispatchCbfBoundaryInputs();
    double schedulerStepFrames() const;
    double alignmentModifiedDelta(double native);
    void observeCbfPlayerUpdate(PlayerObject*,float);
    bool pending() const {return m_action!=Action::None;}
    PlayLayer* currentLayer() const {return layer&&m_layerRef&&m_layerRef->lock().data()==layer?layer:nullptr;}
    bool owns(PlayLayer const* p) const {return p&&p==layer&&p==currentLayer();}
    Frame frame() const;
    void attach(PlayLayer*);
    void detach(PlayLayer*);
    void sceneExited(PlayLayer*);
    CheckpointObject* checkpointForRestore(PlayLayer*,CheckpointObject*);
    bool controlsCheckpoint(PlayLayer*,CheckpointObject*) const;
    void checkpointCreated(PlayLayer*,CheckpointObject*);
    void checkpointLoaded(PlayLayer*,CheckpointObject*);
    void beforePlayerCheckpointLoad(PlayerObject*,PlayerCheckpoint*);
    void afterPlayerCheckpointLoad(PlayerObject*,PlayerCheckpoint*);
    PlayLayer* syncActiveLayer();
    void loadSessionData();
    geode::Result<> select(fs::path const&);
    geode::Result<> record(bool newMacro=false);
    geode::Result<> unloadProfile();
    bool resumingRecording() const {return m_resumeRecording;}
    void stopRecording(bool completed=false);
    geode::Result<> start(bool replayOnly=false,bool debugStart=false);
    geode::Result<> openSettings();
    bool settingsOpen() const;
    void stop(std::string const& why="Stopped; completed windows saved");
    void toggleDebug(){debug=!debug;updateStatus();}
    double debugSpeed() const{return geode::Mod::get()->getSettingValue<double>("debug-speed");}
    void noteCollision(PlayerObject*,GameObject*);
    geode::Result<> deleteMacro(fs::path const&);
    geode::Result<fs::path> duplicateMacro(fs::path const&);
    geode::Result<> renameMacro(fs::path const&,std::string const&);
    bool schedulerTransition();
    bool prepareClock(); // true: a control-only CBF priming callback
    void finishClock();
    bool beforeTick(); // false means a boundary transition, do not run physics
    void afterTick();
    void enterInputPhase(InputPhase,bool dispatch=true);
    void input(bool down,int button,PlayerObject*);
    void beginInputDispatch(bool nativePlayer1){if(m_dispatchDepth++==0){m_nativePlayer1=nativePlayer1;m_dispatchRecorded=false;}}
    void endInputDispatch(){if(m_dispatchDepth>0)--m_dispatchDepth;}
    void suppressRecording(bool suppress){if(suppress)++m_recordingSuppression;else if(m_recordingSuppression>0)--m_recordingSuppression;}
    void discardMenuInputs(){if(recording&&layer)layer->m_queuedButtons.clear();}
    void beginReset(){
        m_resetting=true;
        if(!m_internalReset){
            m_loadedPractice=nullptr;
            if(recording&&layer->m_checkpointArray&&layer->m_checkpointArray->count()==0){
                m_drawCursor.clear();m_playInitialDraws=true;
            }
        }
    }
    void resetObserved();
    void onComplete();
    bool onEndAnimation(); // true: consume the request before native side effects
    void requestRecordingCheckpoint();
    bool suppressAutoCheckpoint() const {return running||(replaying&&!(m_resumeRecording&&m_placingCheckpoint));}
    bool reserveRecordingCheckpoint(){return !recording||trimCheckpoints(true);}
    bool deferCheckpoint(){if(recording&&!m_placingCheckpoint){m_checkpointRequested=true;return true;}return false;}
    geode::Result<> load(fs::path const&);
    geode::Result<> saveDisplay(std::map<std::size_t,std::string> const&,std::map<std::size_t,std::string> const& textChanges);
    void refreshMarkers();
    void clearReplayStatistics();
    void advanceReplayFeedback(double seconds);
    std::string levelHash() const;
private:
    bool m_visualsDirty=false;
    struct PlayerState : ButtonState {
        PlayerObject* owner=nullptr;
        mutable bool nativePoseReported=false;
        std::map<int,bool> held;
        TrialMotion<PlayerObject> motion;
        TrialPose<PlayerObject> pose;
        DashSprites dashSprites;
        PlayerCollections collections;
    };
    struct Anchor {
        CheckpointObject* checkpoint=nullptr;
        Frame frame=0;
        std::uint64_t seed=0;
        double extraDelta=0;
        double tickTime=0;
        std::string prefix;
        std::array<PlayerState,2> players;
        TrialItems<GJEffectManager> items;
        TrialLayer<PlayLayer> level;
    };
    // Preserve the phase numbers used by existing diagnostic logs.
    enum class Phase {Advance,Baseline,BaselineVerify,Integer,Refine,CbfSingle,CbfRebase,AccurateBaseline=8,AccurateGrid,AccurateVerify,OptimizeFirst,OptimizeMidpoint,OptimizeRebase,AlignmentPosition=15};
    enum class Action {None,Prepare,FindInput,AtAnchor,TrialDone,Restore,AuditFailed,Recover,RecordFailed,OptimizePosition,OptimizeFilter,OptimizeRebasePosition,AlignmentNext,AlignmentAnchored};
    Phase m_phase=Phase::Advance;
    Action m_action=Action::None;
    Anchor m_anchor;
    struct AlignmentTask {
        Profile previous;
        bool previousExplicit=false,finished=false;
        bool partialPhysicsSeen=false;
        double partialPhysicsDelta=0;
        Anchor origin;
        int sample=0;
        Frame originFrame=0;
        double time=0,step=1;
        std::string id;
        matjson::Value data;
        std::map<int,int> histogram;
        std::map<int,int> censoredHistogram;
        int wide=0,dead=0;
        std::unique_ptr<CbfReferenceSearch> referenceSearch;
    };
    std::unique_ptr<AlignmentTask> m_alignment;
    double physicsTime() const {return m_alignment?m_alignment->time:double(m_frame);}
    double physicsPhase() const {return m_alignment?alignmentPhase(m_alignment->sample):0.;}
    geode::Result<> startAlignment(bool debugStart);
    void nextAlignment();
    void anchorAlignment();
    void alignmentTrialDone();
    void commitAlignment(bool ignored);
    void finishAlignmentTask();
    struct PracticeState {geode::WeakRef<CheckpointObject> point;std::array<PlayerState,2> players;std::uint64_t seed=0;double extraDelta=0;TrialLayer<PlayLayer> level;std::optional<RecordingBoundary> recorded;};
    std::map<CheckpointObject*,PracticeState> m_practiceStates;
    geode::WeakRef<CheckpointObject> m_loadedPractice;
    Anchor m_accurateEntry;
    Anchor m_optimizeOrigin;
    std::optional<AccurateRun> m_accurateRun;
    struct OptimizeTask {
        enum class Stage {Positioning,Filtering,Pair,Rebasing};
        Stage stage=Stage::Filtering;
        Macro committed;
        Profile filter;
        InputPair pair;
        std::optional<OptimizationStep> pendingStep;
        std::unique_ptr<IntegerPlan> firstPlan;
        Frame firstHorizon=0;
        std::vector<int> firstMask;
        std::map<std::size_t,Input> midpointSamples;
        std::optional<bool> midpointExpected;
        std::string traceId;
        matjson::Value trace;
        std::unique_ptr<OptimizeReferenceSearch> referenceSearch;
        std::size_t referenceInput=0;
        bool restartOrigin=false;
        std::set<std::string> acceptedReferences;
    };
    std::unique_ptr<OptimizeTask> m_optimize;
    Profile m_previousAccurate;
    bool m_accurateSeeding=false;
    std::size_t m_pairCursor=0;
    int m_pairY=0;
    std::unique_ptr<AccuratePlan> m_pairPlan;
    std::vector<std::vector<int>> m_accurateDomains;
    struct PairPath {
        Frame frame=0;
        struct Player {float x=0,y=0;double velocity=0;bool upsideDown=false,onGround=false,dashing=false,jump=false,ring=false;float rotationX=0,rotationY=0;double angularVelocity=0;};
        std::array<Player,2> players;
        double time=0;
    };
    std::vector<PairPath> m_pairPath;
    std::size_t m_pairPathCursor=0;
    bool m_pairPathChanged=false;
    Recorder m_recorder;
    std::unique_ptr<AsyncSave<Macro>> m_recordSaver;
    SaveCadence m_recordSaveCadence;
    std::vector<Bounds> m_bounds;
    std::vector<Bounds> m_sourceBounds;
    std::vector<double> m_cbfCenters;
    std::set<std::string> m_cbfRebuilt;
    CbfCheckpointGate m_cbfCheckpointGate;
    std::unique_ptr<CbfReferenceSearch> m_cbfReferenceSearch;
    std::size_t m_cbfReferenceInput=std::numeric_limits<std::size_t>::max();
    std::size_t m_forceCbfSeedInput=std::numeric_limits<std::size_t>::max();
    bool cbfAdjusted() const;
    bool cbfSeedEnabled() const;
    bool maybeRefreshCbfCheckpoint(bool screened,bool ignored);
    void nextCbfReference();
    void auditCbfAccumulation(Input const&,std::size_t);
    std::future<std::vector<Bounds>> m_preparation;
    std::unique_ptr<IntegerPlan> m_integer;
    std::unique_ptr<ContinuousPlan> m_continuous;
    bool m_trialRejected=false;
    std::ofstream m_cbfTrace;
    matjson::Value m_targetInputTrace;
    void startCbfTrace();
    void writeCbfTrace(matjson::Value const&);
    void traceCbfTrial();
    void captureCbfTarget(PlayerObject*);
    void queueCbfInput(ScheduledInput const&);
    matjson::Value cbfPlayerState(PlayerObject*) const;
    void traceCbfCheckpoint(char const* event);
    void rebuildCbfBounds();
    bool prepareCbfReference();
    void adoptCbfReference();
    Measurement m_work;
    bool m_comparisonPass=false;
    bool comparisonEnabled() const {return profile.config.compareRelease&&!profile.config.accurate&&!profile.config.optimize&&!m_accurateSeeding&&!m_optimize;}
    bool measurementPending(std::size_t i) const {auto const& row=profile.results.at(i);return !row.complete||(comparisonEnabled()&&macro.inputs.at(i).down&&!row.releaseComparison);}
    bool nextComparisonRelease();
    bool shouldTryLinkedRelease() const;
    std::vector<ScheduledInput> m_schedule;
    AttemptEvidence m_evidence;
    CompletionGate m_completion;
    CbfRecording m_cbfRecording;
    struct PendingCbfInput : ScheduledInput {Frame tick=0;double timestamp=0,begin=0,end=0;};
    std::deque<PendingCbfInput> m_cbfPending;
    std::deque<ScheduledInput> m_cbfBoundaryInputs;
    PrefixAudit m_prefixAudit;
    bool m_integrityFailure=false;
    IntegrityPlayers integrityPlayers() const;
    bool auditPrefix(PrefixStage,double);
    bool rejectTrialIntegrity(std::string const&,matjson::Value const& details=matjson::Value(nullptr));
    bool auditCbfFrameClock();
    std::optional<double> m_endpointTime;
    double m_cbfClockBegin=0,m_cbfClockEnd=0;
    geode::Ref<cocos2d::CCActionManager> m_primingActionManager;
    geode::Ref<cocos2d::CCSet> m_primingActionTargets;
    bool m_cbfPrimingTick=false;
    ReferencePath m_referencePath;
    struct PendingTrial {Phase phase;double offset,horizon;int variant,y;};
    std::optional<PendingTrial> m_prefixTrial;
    RecoveryBudget m_recoveryBudget;
    std::string m_originTrialsKey;
    bool m_rebuilding=false,m_freshAnchor=false;
    geode::Ref<CheckpointObject> m_runStart;
    std::optional<std::uint64_t> m_startSeed;
    TriggerCursor m_drawCursor;
    TriggerTape m_initialDraws;
    bool m_captureInitialDraws=false,m_playInitialDraws=false;
    void resetWithRandomOrigin();
    void restoreRandomOrigin();
    void startRandomPlayback(Frame start);
    std::string recoveryKey() const;
    bool requestRecovery(std::string const& reason);
    void recoverInput();
    bool rewindMeasurementStart(bool startPosOrigin=false);
    bool replayTrialPrefix();
    bool finishRebuiltAnchor();
    void beginRestoredTrial();
    std::string trialRouteName() const;
    std::optional<ReplayStatisticsSnapshot> m_replayStatisticsFinished;
    bool m_progressiveReplayMarkers=false;
    std::string m_sceneLevelHash;
    std::string m_sceneOverlayKey;
    bool m_profileExplicitlyLoaded=false;
    bool m_resumeLoadedAccurate=false;
    PlayerCenters playerCenters() const;
    bool recordingReference() const;
    void sampleReferencePath();
    std::optional<bool> currentOutcome(double until);
    std::size_t m_input=0,m_scheduleCursor=0,m_refineWindow=0;
    Frame m_frame=0,m_anchorFrame=0,m_tickFrame=0,m_lastLiveFrame=0;
    double m_horizon=0;
    double m_offset=0,m_alive=0,m_dead=0,m_clock=0,m_interval=0;
    float m_oldTimeScale=1;
    int m_variant=0,m_refineSide=0,m_iterations=0,m_warmup=0;
    bool m_result=false,m_inTick=false,m_internalReset=false,m_resetting=false,m_simulatingTick=false,m_cbfSaved=false,m_cbfEnabled=false;
    bool m_oldSoft=false,m_oldSteps=false,m_oldPrecision=true,m_oldSilent=false;
    bool m_hasBypass=false,m_oldBypass=false;
    bool m_oldBetween=false,m_oldClickOnSteps=false;
    int m_dispatchDepth=0,m_recordingSuppression=0;
    bool m_nativePlayer1=true,m_dispatchRecorded=false;
    InputPhase m_inputPhase=InputPhase::TickStart;
    int m_nativeStepCount=0;
    bool m_referenceMismatch=false,m_auditReferences=false;
    bool m_preparingTask=false;
    bool m_checkpointRequested=false,m_placingCheckpoint=false;
    std::vector<Window> m_refined;
    std::string m_dingPath;
    bool m_dingReady=false;
    std::optional<geode::WeakRef<PlayLayer>> m_layerRef;
    geode::WeakRef<cocos2d::CCNode> m_markers;
    geode::WeakRef<cocos2d::CCNode> m_settingsPopup;
    std::map<std::size_t,geode::WeakRef<cocos2d::CCNode>> m_markerRows;
    geode::WeakRef<cocos2d::CCLabelBMFont> m_statusLabel;
    geode::WeakRef<cocos2d::CCNode> m_statistics;
    geode::WeakRef<cocos2d::CCNodeRGBA> m_replayFrameLabel,m_replayMsLabel;
    ReplayFeedbackLines m_replayFeedback;
    ReplayStatistics m_replayStatistics;
    bool m_replayHasWindows=false;
    void releaseAnchor();
    bool trimCheckpoints(bool reserveSlot=false);
    void closeSession();
    geode::Result<> prepareLivePlayer(bool respawn=true);
    geode::Result<> restoreMacroOrigin();
    geode::Result<> beginRecording(Macro source,fs::path const& path);
    void finishRecordingResume();
    RecordingBoundary recordingBoundary() const;
    bool recordingBoundaryMatches(RecordingBoundary const&) const;
    Macro recordingSnapshot(bool completed) const;
    bool m_resumeRecording=false;
    std::size_t m_resumeCursor=0;
    bool placeRecordingSnapshot();
    RecordingBoundary m_recordBoundary;
    geode::Ref<CheckpointObject> m_recordOrigin;
    void restorePlayerInput(PlayerObject*,PlayerState const&);
    bool restorePlayerState(PlayerObject*,PlayerState const&);
    std::array<PlayerState,2> capturePlayers();
    std::array<PlayerState,2> const* checkpointPlayers(PlayLayer*,CheckpointObject*) const;
    bool capture();
    bool restore();
    void findInput();
    void beginAccuratePairs();
    void findAccuratePair();
    void nextAccurateTrial();
    void launchAccurate(int x,int y);
    void finishAccuratePair();
    bool pairActive() const;
    InputPair const& currentPair() const;
    geode::Result<> rewindOptimizeOrigin();
    bool restoreEntry();
    bool restoreOptimizeOrigin();
    geode::Result<> beginOptimize();
    void positionOptimizeFrontier();
    void finishOptimizeFrontier();
    bool useOptimizeFrontier();
    void prepareOptimizeFilter();
    void beginOptimizePair();
    void findOptimizeInput();
    void finishOptimizePair();
    void commitOptimizeMidpoint();
    void skipOptimizeInputs();
    void beginOptimizeFirst();
    void nextOptimizeFirst();
    void finishOptimizeMidpoint();
    void beginOptimizeReference(std::string const& reason);
    void positionOptimizeReference();
    void nextOptimizeReference();
    void finishOptimizeReference();
    void anchored();
    void launch(double offset,int variant=0);
    void trialDone();
    void consume(bool);
    void nextInteger();
    void nextContinuous();
    void beginRefine();
    void nextRefine();
    void commit(bool ignored=false);
    void buildSchedule(bool trial);
    void inject(Input const&);
    void dispatchInputs(InputPhase);
    void auditInput(Input const&,std::size_t);
    void auditPairPath();
    geode::Result<> save();
    PhysicsBypass m_physicsBypass;
    geode::Result<> configure(bool cbf);
    void setCbf(bool);
    void restoreSettings();
    void updateStatus();
    void refreshStatistics();
    void visitReplayWindow(std::size_t index);
    void publishEditorWindows(bool onlyCurrent=false);
    void updateStatisticsVisibility();
    void refreshReplayFeedback();
    void prepareDing();
    void playWindowDing(std::size_t inputIndex);
};
} // namespace fwc
