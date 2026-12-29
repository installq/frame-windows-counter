#include "GeodeFiles.hpp"
#include "Engine.hpp"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <Geode/utils/string.hpp>
using namespace geode::prelude;
namespace fwc {
void Engine::writeCbfTrace(matjson::Value const& value){
    if(!m_cbfTrace.is_open())return;
    try{m_cbfTrace<<value.dump(matjson::NO_INDENTATION)<<'\n';m_cbfTrace.flush();if(m_cbfTrace)return;}catch(std::exception const&){}
    m_cbfTrace.close();log::warn("FWC CBF diagnostic write failed; measurement continues");
}
void Engine::startCbfTrace(){
    if(m_cbfTrace.is_open())m_cbfTrace.close();
    if(!Mod::get()->getSettingValue<bool>("cbf-debug-log"))return;
    auto stamp=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    std::error_code error;auto directory=Mod::get()->getSaveDir().toStdPath().unwrap()/"diagnostics";fs::create_directories(directory,error);
    if(error){log::warn("FWC cannot create diagnostic directory: {}",error.message());return;}
    auto path=directory/fmt::format("cbf-{}.jsonl",stamp);
    m_cbfTrace.open(path,std::ios::binary|std::ios::trunc);
    if(!m_cbfTrace.is_open()){log::warn("FWC cannot open CBF debug log {}",fwc::pathText(path));return;}
    log::info("FWC CBF debug log: {}",fwc::pathText(path));
    auto observer=m_cbfRecording.connect();
    auto priorities=matjson::Value::array();
    for(auto* mod:{Mod::get(),Loader::get()->getLoadedMod("syzzi.click_between_frames"),Loader::get()->getLoadedMod("eclipse.eclipse-menu")})if(mod)for(auto* hook:mod->getHooks())if(hook->getDisplayName().ends_with("CCScheduler::update")||hook->getDisplayName().ends_with("PlayerObject::update")||hook->getDisplayName().ends_with("PlayerObject::updateRotation"))priorities.push(matjson::makeObject({{"mod",mod->getID()},{"hook",std::string(hook->getDisplayName())},{"priority",hook->getPriority()}}));
    auto inputs=matjson::Value::array();
    for(std::size_t i=0;i<macro.inputs.size();++i){auto const& input=macro.inputs[i];inputs.push(matjson::makeObject({{"index",i},{"input-number",i+1},{"time",inputTime(input,true)},{"down",input.down},{"player2",input.player2},{"native-player1",input.nativePlayer1},{"button",input.button},{"phase",phaseName(input.phase)},{"recorded-x",input.x},{"recorded-y",input.y},{"reference",i<m_cbfCenters.size()?m_cbfCenters[i]:0}}));}
    writeCbfTrace(matjson::makeObject({{"event","start"},{"version",Mod::get()->getVersion().toVString()},{"macro",macro.name},{"macro-file",fwc::pathText(selected.filename())},{"macro-hash",profile.hash},{"source-cbf",macro.cbf},{"config",profile.config.key()},{"distance",DefaultPathDistance},{"endpoint-distance-failure-policy","reject shifted candidate and retry current anchor; normal-control integrity recovery unchanged"},{"solver",SolverVersion},{"completion-policy",CompletionPolicy},{"cbf-bisection-steps",profile.config.bisectionSteps},{"cbf-boundary-guard",cbfBoundaryGuard(profile.config.bisectionSteps)},{"level",profile.level},{"macro-first",macro.first},{"macro-last",macro.last},{"macro-inputs",inputs},{"endpoint-reference-policy",EndpointReferencePolicy},{"cbf-timestamp-policy",CbfTimestampPolicy},{"cbf-clock-policy",CbfClockPolicy},{"trial-integrity-policy",TrialIntegrityPolicy},{"cbf-resume-policy",CbfResumePolicy},{"scheduler-hooks",priorities},{"clock-observer",observer?"verified CBF 1.5.2 read-only interface":observer.unwrapErr()},{"recovery-policy","checkpoint trials; one origin checkpoint rebuild on drift or failed baseline; no mandatory boundary audit"},{"integrity-recovery","one checkpoint rebuild; current-input origin trials after repeated fault; stop on further origin inconsistency"}}));
}
void Engine::observeCbfPlayerUpdate(PlayerObject* player,float dt){
    if((!running&&!replaying)||!m_cbfEnabled||!m_simulatingTick||!layer||player!=layer->m_player1||m_input>=macro.inputs.size()||pending())return;
    // This hook is also called recursively for CBF's own substeps. Only the
    // outer call precedes its split decision and has a comparable frame state.
    if(auto native=m_cbfRecording.runtime();native&&native->substep)return;
    if(auto native=m_cbfRecording.runtime();native&&native->steps!=1){rejectTrialIntegrity("Controlled interval has an unexpected native physics step count");return;}
    if(!running)return;
    if(m_alignment&&m_phase==Phase::AlignmentPosition){
        double expected=schedulerStepFrames()/4.*std::min(1.f,layer->m_gameState.m_timeWarp);
        if(std::abs(dt-expected)>std::max(1e-8,std::abs(expected)*1e-5)){rejectTrialIntegrity("Alignment partial interval was quantized by another physics hook");return;}
        m_alignment->partialPhysicsSeen=true;m_alignment->partialPhysicsDelta=dt;
    }
    double target=inputTime(macro.inputs[m_input],true)+(m_cbfCenters.empty()?0:m_cbfCenters[m_input])+m_offset;
    if(std::abs(double(m_frame)-std::floor(target))>1)return;
    if(!auditPrefix(PrefixStage::BeforeCbfUpdate,physicsTime()))return;
    if(!m_cbfTrace.is_open())return;
    auto value=matjson::makeObject({{"event","player-before-cbf-update"},{"index",m_input},{"input-number",m_input+1},{"game-frame",frame()},{"tick-frame",m_frame},{"offset",m_offset},{"variant",m_variant},{"dt",dt},{"target-time",target},{"player",cbfPlayerState(player)}});
    value["physics-time"]=physicsTime();value["alignment-phase"]=physicsPhase();
    if(auto native=m_cbfRecording.runtime()){
        value["native-last-frame"]=native->begin;value["native-current-frame"]=native->end;value["native-steps"]=native->steps;value["native-mid-step"]=native->substep;value["captured-frame"]=native->capturedFrame;value["captured-begin"]=native->capturedBegin;
    }
    writeCbfTrace(value);
}
matjson::Value Engine::cbfPlayerState(PlayerObject* player) const{
    if(!player)return matjson::Value(nullptr);
    auto held=player->m_holdingButtons.find(1);
    auto state=matjson::makeObject({{"x",player->getPositionX()},{"y",player->getPositionY()},{"vy",player->m_yVelocity},{"rotation-x",player->getRotationX()},{"rotation-y",player->getRotationY()},{"angular-speed",player->m_rotationSpeed},{"ground",player->m_isOnGround},{"slope",player->m_isOnSlope},{"held",held!=player->m_holdingButtons.end()&&held->second},{"jump-buffered",player->m_jumpBuffered},{"dead",player->m_isDead},{"gravity",player->m_gravity},{"speed",player->m_speedMultiplier},{"dash",player->m_isDashing},{"upside-down",player->m_isUpsideDown},{"ship",player->m_isShip},{"wave",player->m_isDart},{"robot",player->m_isRobot},{"vehicle-size",player->m_vehicleSize}});
    if(player->m_iconSprite){state["icon-rotation-x"]=player->m_iconSprite->getRotationX();state["icon-rotation-y"]=player->m_iconSprite->getRotationY();}
    if(player->m_iconGlow){state["glow-rotation-x"]=player->m_iconGlow->getRotationX();state["glow-rotation-y"]=player->m_iconGlow->getRotationY();}
    return state;
}
void Engine::captureCbfTarget(PlayerObject* player){
    if(m_cbfTrace.is_open())m_targetInputTrace=cbfPlayerState(player);
}
void Engine::queueCbfInput(ScheduledInput const& item){
    auto const& input=macro.inputs.at(item.index);
    double fraction=substepFraction(item.time,physicsTime(),schedulerStepFrames());
    if(fraction==0){
        m_cbfBoundaryInputs.push_back(item);
        writeCbfTrace(matjson::makeObject({{"event","boundary-input-queued"},{"event-index",item.index},{"time",item.time},{"physics-time",physicsTime()}}));
        return;
    }
    double timestamp=cbfPlaybackTimestamp(m_cbfClockBegin,m_cbfClockEnd,fraction,profile.config.bisectionSteps);
    if(m_cbfTrace.is_open()){
        double queuedFraction=(timestamp-m_cbfClockBegin)/(m_cbfClockEnd-m_cbfClockBegin);
        bool guarded=fraction<cbfBoundaryGuard(profile.config.bisectionSteps)||m_cbfClockBegin+(m_cbfClockEnd-m_cbfClockBegin)*fraction==m_cbfClockBegin;
        writeCbfTrace(matjson::makeObject({{"event","input-queued"},{"index",m_input},{"input-number",m_input+1},{"event-index",item.index},{"event-number",item.index+1},{"scheduled-time",item.time},{"queued-time",physicsTime()+schedulerStepFrames()*queuedFraction},{"physics-time",physicsTime()},{"queued-timestamp",timestamp},{"requested-fraction",fraction},{"queued-fraction",queuedFraction},{"frame-start-guard",guarded},{"endpoint-marker",item.endpoint},{"down",input.down},{"variant",m_variant},{"offset",m_offset},{"clock-begin",m_cbfClockBegin},{"clock-end",m_cbfClockEnd}}));
    }
    layer->queueButton(input.button,input.down,!input.nativePlayer1,timestamp);
    m_cbfPending.push_back(PendingCbfInput{item,m_frame,timestamp,m_cbfClockBegin,m_cbfClockEnd});
}
void Engine::dispatchCbfBoundaryInputs(){
    if(!m_cbfEnabled||!m_simulatingTick||pending())return;
    if(m_cbfBoundaryInputs.empty())return;
    auto native=m_cbfRecording.runtime();
    if(!native||!native->captured||!native->framePrimed||!cbfBoundaryClockMatches(m_frame,m_cbfClockBegin,m_cbfClockEnd,native->capturedFrame,native->capturedBegin,native->end,native->steps)){
        rejectTrialIntegrity("Boundary command's captured CBF interval differs from the scheduler");return;
    }
    while(!m_cbfBoundaryInputs.empty()&&!pending()){
        auto item=m_cbfBoundaryInputs.front();m_cbfBoundaryInputs.pop_front();
        if(item.time!=physicsTime()){rejectTrialIntegrity("Boundary command is not at the restored physics grid boundary");return;}
        auto const& event=macro.inputs.at(item.index);
        if(!item.endpoint&&item.index==m_input&&!auditPrefix(PrefixStage::BeforeInput,item.time))return;
        if(running&&m_phase!=Phase::Advance&&(item.endpoint||item.time>=m_horizon)){
            m_endpointTime=m_horizon;sampleReferencePath();
            if(!pending())if(auto result=currentOutcome(m_horizon)){m_result=*result;m_action=Action::TrialDone;}
            return;
        }
        if(running&&recordingReference()&&item.index==m_input){
            if(auto* p=event.player2?layer->m_player2:layer->m_player1){auto pos=p->getPosition();m_work.hasPosition=true;m_work.x=pos.x;m_work.y=pos.y;}
        }
        auditCbfAccumulation(event,item.index);if(pending())return;
        if(running&&m_phase!=Phase::Advance&&item.index==m_input){captureCbfTarget(event.player2?layer->m_player2:layer->m_player1);m_evidence.targetDispatched=true;}
        writeCbfTrace(matjson::makeObject({{"event","boundary-input-dispatched"},{"event-index",item.index},{"time",item.time},{"stage","native command end, before PlayerObject update"}}));
        inject(event);
        if(replaying){visitReplayWindow(item.index);playWindowDing(item.index);}
    }
}
void Engine::traceCbfCheckpoint(char const* event){
    if(!m_cbfTrace.is_open()||!running||!profile.config.cbf)return;
    DashSprites current;current.capture(layer->m_player1);
    writeCbfTrace(matjson::makeObject({{"event","dash-checkpoint-state"},{"checkpoint-event",event},{"index",m_input},{"frame",frame()},{"anchor",m_anchor.frame},{"policy",CheckpointRotationPolicy},{"saved",m_anchor.players[0].dashSprites.describe()},{"actual",current.describe()}}));
    writeCbfTrace(matjson::makeObject({{"event",event},{"index",m_input},{"input-number",m_input+1},{"phase",int(m_phase)},{"offset",m_offset},{"variant",m_variant},{"horizon",m_horizon},{"frame",frame()},{"anchor",m_anchor.frame},{"requested-anchor",m_anchorFrame},{"rebuilt",m_cbfRebuilt.contains(recoveryKey())},{"rng",GameToolbox::getfast_srand()},{"anchor-rng",m_anchor.seed},{"extra-delta",layer->m_extraDelta},{"anchor-extra-delta",m_anchor.extraDelta},{"player1",cbfPlayerState(layer->m_player1)},{"player2",cbfPlayerState(layer->m_player2)}}));
}
void Engine::traceCbfTrial(){
    if(!m_cbfTrace.is_open()||m_input>=macro.inputs.size())return;
    auto scheduled=[&](std::size_t index){if(!m_trialRejected)for(auto const& event:m_schedule)if(!event.endpoint&&event.index==index)return matjson::Value(event.time);return matjson::Value(nullptr);};
    auto release=macro.inputs[m_input].down?nextKind(macro,m_input,false):std::nullopt;
    char const* phase=m_phase==Phase::Baseline?"baseline":m_phase==Phase::CbfRebase?"reference-search":m_phase==Phase::Advance?"advance":m_phase==Phase::Refine?"multi-refine":"probe";
    auto value=matjson::makeObject({{"event","trial"},{"index",m_input},{"input-number",m_input+1},{"frame",macro.inputs[m_input].frame},{"fraction",macro.inputs[m_input].fraction},{"down",macro.inputs[m_input].down},{"phase",phase},{"offset",m_offset},{"reference",m_cbfCenters.empty()?0:m_cbfCenters[m_input]},{"variant",m_variant},{"comparison",m_comparisonPass},{"origin-rebuilt",m_cbfRebuilt.contains(recoveryKey())},{"anchor",m_anchor.frame},{"requested-anchor",m_anchorFrame},{"game-frame",frame()},{"horizon",m_horizon},{"endpoint-time",m_endpointTime?matjson::Value(*m_endpointTime):matjson::Value(nullptr)},{"target-time",scheduled(m_input)},{"alive",m_result},{"target-dispatched",m_evidence.targetDispatched},{"collision",m_evidence.collision},{"completion",m_evidence.completion},{"path-rejected",m_evidence.pathDiverged},{"rejected-order",m_trialRejected},{"target-state",m_targetInputTrace},{"end-player1",cbfPlayerState(layer->m_player1)},{"end-player2",cbfPlayerState(layer->m_player2)}});
    if(m_input<m_bounds.size()){auto const& bounds=m_bounds[m_input];value["bounds"]=matjson::makeObject({{"left",bounds.left},{"right",bounds.right}});}
    if(m_phase==Phase::CbfSingle&&m_continuous){
        auto state=m_continuous->progress();
        value["binary"]=matjson::makeObject({{"endpoint",state.endpoint},{"side",state.side==0?"early":"late"},{"iteration",state.iterations},{"pending",state.pending?matjson::Value(*state.pending):matjson::Value(nullptr)},{"early-alive",state.alive[0]},{"early-dead",state.dead[0]},{"late-alive",state.alive[1]},{"late-dead",state.dead[1]},{"early-endpoint-tested",state.endpointTested[0]},{"late-endpoint-tested",state.endpointTested[1]}});
    }
    if(m_phase==Phase::Refine)value["binary"]=matjson::makeObject({{"side",m_refineSide},{"iteration",m_iterations},{"alive",m_alive},{"dead",m_dead}});
    auto neighbours=matjson::Value::array();
    if(!m_trialRejected)for(auto const& event:m_schedule)if(!event.endpoint&&((event.index+2>=m_input&&event.index<=m_input+3)||(release&&event.index==*release)))neighbours.push(matjson::makeObject({{"index",event.index},{"input-number",event.index+1},{"source-time",inputTime(macro.inputs[event.index],true)},{"scheduled-time",event.time},{"down",macro.inputs[event.index].down}}));
    value["scheduled-neighbours"]=neighbours;
    auto expected=m_referencePath.endpoint(m_endpointTime.value_or(physicsTime()));
    if(expected){auto reference=matjson::Value::array();for(int i=0;i<2;++i)reference.push(matjson::makeObject({{"active",expected->centers.active[i]},{"x",expected->centers.position[i].x},{"y",expected->centers.position[i].y}}));value["endpoint-reference"]=reference;value["reference-interpolated"]=expected->interpolated;}
    value["physics-time"]=physicsTime();value["alignment-phase"]=physicsPhase();
    value["release-time"]=release?scheduled(*release):matjson::Value(nullptr);writeCbfTrace(value);
}
void Engine::rebuildCbfBounds(){
    for(std::size_t i=0;i<m_bounds.size();++i){
        bool effective=m_bounds[i].effective;
        m_sourceBounds[i]=referenceDomain(macro,i,true);m_sourceBounds[i].effective=effective;
        try{m_bounds[i]=plannedReferenceBounds(m_sourceBounds[i],m_cbfCenters[i],profile.config.radius);}
        catch(std::exception const& error){throw std::runtime_error(fmt::format("CBF input #{} f{}: reference {:+}f, legal [{},{}]: {}",i+1,macro.inputs[i].frame,m_cbfCenters[i],m_sourceBounds[i].left,m_sourceBounds[i].right,error.what()));}
        m_bounds[i].effective=effective;
    }
}
bool Engine::prepareCbfReference(){
    auto const& domain=m_sourceBounds.at(m_input);double center=m_cbfCenters.at(m_input);
    if(center>=domain.left&&center<=domain.right)return true;
    if(center!=0){stop(fmt::format("CBF input #{} has an invalid saved reference {:+}f; legal [{},{}]",m_input+1,center,domain.left,domain.right));return false;}
    m_cbfReferenceSearch=std::make_unique<CbfReferenceSearch>(domain);m_cbfReferenceInput=m_input;
    auto candidate=m_cbfReferenceSearch->next();
    if(!candidate){stop(fmt::format("CBF input #{} f{} has no legal integer reference in [{},{}]; completed results kept, macro unchanged",m_input+1,macro.inputs[m_input].frame,domain.left,domain.right));return false;}
    m_cbfCenters[m_input]=*candidate;m_bounds[m_input]=referenceBounds(domain,*candidate,profile.config.radius);
    log::info("FWC CBF input #{} f{}: source +0 lies outside legal [{},{}]; testing reference {:+}f before measuring. Source macro unchanged.",m_input+1,macro.inputs[m_input].frame,domain.left,domain.right,*candidate);
    writeCbfTrace(matjson::makeObject({{"event","reference-required"},{"index",m_input},{"input-number",m_input+1},{"frame",macro.inputs[m_input].frame},{"source-reference",center},{"candidate",*candidate},{"legal-left",domain.left},{"legal-right",domain.right}}));
    return true;
}
void Engine::adoptCbfReference(){
    auto& result=profile.results[m_input];
    if(result.referenceOffset==m_cbfCenters[m_input])return;
    // This +0 survived at the rebuilt checkpoint. Keep it in the prefix for
    // subsequent inputs, and invalidate future windows whose context changed.
    for(std::size_t i=m_input+1;i<profile.results.size();++i){auto display=profile.results[i].display;auto custom=profile.results[i].customLabel;profile.results[i]={};profile.results[i].index=i;profile.results[i].display=std::move(display);profile.results[i].customLabel=std::move(custom);m_cbfCenters[i]=0;}
    result.referenceOffset=m_cbfCenters[m_input];
    auto schedule=trialSchedule(macro,macro.first,m_input,0,false,true,verifiedPrefixCenters(m_cbfCenters,m_input));
    for(auto const& event:schedule)if(event.index>m_input){
        double offset=event.time-inputTime(macro.inputs[event.index],true);
        m_cbfCenters[event.index]=offset;profile.results[event.index].referenceOffset=offset;
    }
    rebuildCbfBounds();
    if(m_cbfTrace.is_open())writeCbfTrace(matjson::makeObject({{"event","reference-adopted"},{"index",m_input},{"input-number",m_input+1},{"offset",result.referenceOffset}}));
    auto saved=save();if(!saved){stop(saved.unwrapErr());return;}refreshMarkers();
}
bool Engine::cbfAdjusted() const{return std::any_of(m_cbfCenters.begin(),m_cbfCenters.begin()+std::min(m_input+1,m_cbfCenters.size()),[](double value){return value!=0;});}
bool Engine::cbfSeedEnabled() const{return profile.config.cbf&&(m_cbfCheckpointGate.enabled()||m_comparisonPass||profile.config.swa||macro.cbf||cbfAdjusted()||m_forceCbfSeedInput==m_input);}
bool Engine::maybeRefreshCbfCheckpoint(bool screened,bool ignored){
    if(!running||!profile.config.cbf||profile.config.accurate||m_optimize)return false;
    double reference=m_cbfCenters.at(m_input);
    if(!m_cbfCheckpointGate.take(m_input,reference,profile.config.swa,screened,ignored))return false;
    m_anchorFrame=static_cast<Frame>(std::floor(inputTime(macro.inputs[m_input],true)+reference+m_bounds[m_input].left));
    // Discard preliminary probes. Baseline and the full search restart using
    // the new snapshot; completed inputs and the original comparison pass stay.
    m_integer.reset();m_continuous.reset();m_work={};m_work.index=m_input;m_work.referenceOffset=reference;m_refined.clear();
    m_referencePath.clear();m_prefixTrial.reset();
    m_phase=Phase::Baseline;m_offset=0;m_variant=0;m_pairY=0;
    m_horizon=horizonTime(macro,m_input,true,0);setCbf(true);
    auto saved=save();if(!saved){stop(saved.unwrapErr());return true;}
    if(!replayTrialPrefix()){stop("Could not rebuild the selected CBF input checkpoint from the macro origin");return true;}
    log::info("FWC CBF #{} initial screen retained input; forced origin f{} -> fresh checkpoint f{}, reference {:+}f",m_input+1,macro.first,m_anchorFrame,reference);
    status=fmt::format("CBF #{}: forced origin replay -> fresh checkpoint f{}",m_input+1,m_anchorFrame);updateStatus();return true;
}
void Engine::nextCbfReference(){
    if(m_comparisonPass){stop("Comparison +0 still fails after origin rebuild; original result retained, reference timing unchanged");return;}
    if(m_sourceBounds.size()!=macro.inputs.size()||!m_anchor.checkpoint){stop("Cannot search CBF references without a rebuilt checkpoint and legal bounds");return;}
    if(m_cbfReferenceInput!=m_input||!m_cbfReferenceSearch){
        auto range=plannedReferenceBounds(m_sourceBounds[m_input],0,profile.config.radius);
        m_cbfReferenceSearch=std::make_unique<CbfReferenceSearch>(range);m_cbfReferenceInput=m_input;
    }
    auto candidate=m_cbfReferenceSearch->next();
    if(!candidate){stop(fmt::format("CBF input #{}: no surviving reference at +1,-1,+2,-2,... within F; completed results saved",m_input+1));return;}
    m_cbfCenters[m_input]=*candidate;m_bounds[m_input]=referenceBounds(m_sourceBounds[m_input],*candidate,profile.config.radius);
    m_integer.reset();m_continuous.reset();m_work={};m_work.index=m_input;m_work.referenceOffset=*candidate;m_refined.clear();
    m_referencePath.clear();m_phase=Phase::CbfRebase;setCbf(true);launch(0);
    auto left=static_cast<Frame>(std::floor(inputTime(macro.inputs[m_input],true)+*candidate+m_bounds[m_input].left));
    if(m_anchor.frame>left){m_anchorFrame=left;if(!replayTrialPrefix()){stop("Could not rebuild an earlier checkpoint for this CBF reference");return;}}
    log::info("FWC CBF #{} searching reference {:+}f (240 Hz); legal original interval [{},{}]",m_input+1,*candidate,m_sourceBounds[m_input].left,m_sourceBounds[m_input].right);
    status=fmt::format("CBF #{}: finding surviving reference {:+}f",m_input+1,*candidate);updateStatus();
}
void Engine::auditCbfAccumulation(Input const& event,std::size_t index){
    if(!running||!m_cbfEnabled||m_rebuilding||m_cbfRebuilt.contains(recoveryKey())||!event.reference||macro.level!=levelHash())return;
    bool normal=m_phase==Phase::Advance||m_phase==Phase::Baseline||(m_phase==Phase::Refine&&m_iterations==-3);
    if(!normal)return;
    // A deliberately shifted local reference changes its own tail. Only
    // source-prefix comparisons still describe the recorded trajectory.
    for(std::size_t i=0;i<m_cbfCenters.size()&&i<=std::min(index,m_input);++i)if(m_cbfCenters[i]!=0)return;
    auto* player=event.player2?layer->m_player2:layer->m_player1;if(!player)return;
    auto position=player->getPosition();double distance=std::hypot(double(position.x)-event.x,double(position.y)-event.y);
    if(std::isfinite(distance)&&distance>DefaultPathDistance){
        log::warn("FWC CBF accumulated path distance {} > {} at source input #{}; rebuilding measurement #{} from origin",distance,DefaultPathDistance,index+1,m_input+1);
        requestRecovery("CBF accumulated path drift exceeded the distance limit; rebuilding from origin");
    }
}
bool Engine::acceptCbfButton(bool down,int button,bool player1){
    if(pending())return false;
    if(m_cbfPending.empty())return rejectTrialIntegrity("CBF delivered an input that was not queued by this trial");
    auto item=m_cbfPending.front();auto const& expected=macro.inputs[item.index];
    auto native=m_cbfRecording.runtime();
    auto accepted=m_cbfRecording.accepted(button,down,player1,m_frame);
    bool identity=expected.down==down&&expected.button==button&&expected.nativePlayer1==player1;
    bool clock=native&&native->captured&&accepted&&cbfQueuedClockMatches(item.tick,item.begin,item.end,item.timestamp,native->capturedFrame,native->capturedBegin,native->end,native->steps,native->substep,native->timestamp,accepted.unwrap());
    if(!identity||!clock){
        auto details=matjson::makeObject({{"event-index",item.index},{"queued-timestamp",item.timestamp},{"queued-tick",item.tick},{"queued-begin",item.begin},{"queued-end",item.end},{"expected-down",expected.down},{"actual-down",down},{"expected-button",expected.button},{"actual-button",button},{"expected-native-player1",expected.nativePlayer1},{"actual-native-player1",player1}});
        if(native){details["native-timestamp"]=native->timestamp;details["native-mid-step"]=native->substep;details["native-steps"]=native->steps;details["captured-begin"]=native->capturedBegin;details["native-end"]=native->end;}
        if(native){details["native-frame-primed"]=native->framePrimed;details["native-splitting-enabled"]=native->splittingEnabled;}
        details["focused"]=GetFocus()!=nullptr;
        if(!accepted)details["accepted-clock-error"]=accepted.unwrapErr();
        return rejectTrialIntegrity("CBF accepted command or timestamp differs from the queued event",details);
    }
    if(!item.endpoint&&item.index==m_input&&!auditPrefix(PrefixStage::BeforeInput,item.time))return false;
    m_cbfPending.pop_front();
    if(m_cbfTrace.is_open()){
        auto value=matjson::makeObject({{"event","input-callback"},{"index",m_input},{"input-number",m_input+1},{"event-index",item.index},{"event-number",item.index+1},{"scheduled-time",item.time},{"source-time",inputTime(expected,true)},{"endpoint-marker",item.endpoint},{"judgment-only",running&&m_phase!=Phase::Advance&&(item.endpoint||item.time>=m_horizon)},{"game-frame",frame()},{"tick-frame",m_frame},{"clock-begin",m_cbfClockBegin},{"clock-end",m_cbfClockEnd},{"offset",m_offset},{"variant",m_variant},{"down",down},{"button",button},{"native-player1",player1},{"state-before-input",cbfPlayerState(expected.player2?layer->m_player2:layer->m_player1)}});
        if(expected.reference)value["recorded-reference"]=matjson::makeObject({{"time",expected.reference->levelTime},{"x",expected.x},{"y",expected.y},{"vy",expected.reference->velocityY}});
        if(auto native=m_cbfRecording.runtime()){
            value["native-last-frame"]=native->begin;value["native-current-frame"]=native->end;value["native-steps"]=native->steps;value["native-mid-step"]=native->substep;value["native-input-timestamp"]=native->timestamp;value["captured-frame"]=native->capturedFrame;value["captured-begin"]=native->capturedBegin;
            auto accepted=m_cbfRecording.accepted(button,down,player1,m_frame);
            if(accepted){auto clock=accepted.unwrap();value["native-event-frame"]=clock.frame;value["native-event-fraction"]=clock.fraction;value["native-boundary"]=clock.nativeBoundary;}
            else value["native-clock-error"]=accepted.unwrapErr();
        }
        writeCbfTrace(value);
    }
    if(running&&m_phase!=Phase::Advance&&(item.endpoint||item.time>=m_horizon)){
        // Native CBF has just simulated to this event's timestamp. Judge
        // before its button executes, and consume the result outside physics.
        m_endpointTime=m_horizon;sampleReferencePath();
        if(pending())return false;
        if(auto outcome=currentOutcome(m_horizon)){m_result=*outcome;m_action=Action::TrialDone;}
        return false;
    }
    if(running&&recordingReference()&&item.index==m_input){
        if(auto* player=expected.player2?layer->m_player2:layer->m_player1){auto position=player->getPosition();m_work.hasPosition=true;m_work.x=position.x;m_work.y=position.y;}
    }
    if(!item.endpoint)auditCbfAccumulation(expected,item.index);
    if(pending())return false;
    if(running&&m_phase!=Phase::Advance&&item.index==m_input){captureCbfTarget(expected.player2?layer->m_player2:layer->m_player1);m_evidence.targetDispatched=true;}
    if(replaying&&!item.endpoint){visitReplayWindow(item.index);playWindowDing(item.index);}
    return true;
}
}
