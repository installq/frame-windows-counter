#include "Engine.hpp"
#include "CheckpointOrder.hpp"
#include <Geode/binding/EndLevelLayer.hpp>
#include <algorithm>
#include <cmath>
#include <utility>
using namespace geode::prelude;
namespace fwc {
std::string Engine::recoveryKey() const{
    return fmt::format("{}:{}:{}:{}{}",profile.config.key(),m_input,m_optimize?int(m_optimize->stage):m_accurateSeeding?100:101,m_optimize?m_optimize->committed.optimization->next:0,m_comparisonPass?":comparison":"");
}
bool Engine::requestRecovery(std::string const& reason){
    if(!running)return false;
    if(m_alignment){status="Alignment trial integrity failed: "+reason+"; completed samples kept";m_action=Action::AuditFailed;return true;}
    status=reason;
    if(m_cbfTrace.is_open()){
        writeCbfTrace(matjson::makeObject({{"event","recovery-requested"},{"index",m_input},{"input-number",m_input+1},{"reason",reason},{"during-origin-rebuild",m_rebuilding}}));
        traceCbfCheckpoint("recovery-state");
    }
    if(m_rebuilding){status="Macro also diverged while replaying from its origin: "+reason;m_action=Action::AuditFailed;}
    else m_action=Action::Recover;
    log::warn("FWC #{} {}: {}",m_input+1,m_rebuilding?"origin replay failed":"checkpoint recovery requested",status);
    if(m_rebuilding){
        auto last=std::find_if(macro.inputs.rbegin(),macro.inputs.rend(),[&](auto const& input){return inputTime(input,m_cbfEnabled)<=frame();});
        auto index=last==macro.inputs.rend()?std::optional<std::size_t>{}:std::optional<std::size_t>(macro.inputs.size()-1-std::size_t(last-macro.inputs.rbegin()));
        auto* player=layer?layer->m_player1:nullptr;
        log::error("FWC origin failure context: measurement #{}, failed f{}, requested anchor f{}, source prefix input {}, saved corrections {}, P1 ({},{}) vy {} held {}. Prior inputs retain accepted reference corrections; future corrections are excluded.",m_input+1,frame(),m_anchorFrame,index?fmt::format("#{} f{}",*index+1,macro.inputs[*index].frame):"none",std::count_if(m_cbfCenters.begin(),m_cbfCenters.end(),[](double value){return value!=0;}),player?player->getPositionX():0,player?player->getPositionY():0,player?player->m_yVelocity:0,player?player->m_holdingButtons[1]:false);
    }
    return true;
}
bool Engine::rewindMeasurementStart(bool startPosOrigin){
    if(!currentLayer()||!layer->m_checkpointArray)return false;
    releaseAnchor();
    auto order=retainCheckpointOrder<Ref<CCObject>>(layer->m_checkpointArray);if(!order)return false;
    std::vector<Ref<CCNode>> endings;
    for(auto* child:CCArrayExt<CCNode*>(layer->getChildren()))if(typeinfo_cast<EndLevelLayer*>(child))endings.emplace_back(child);
    for(auto const& child:endings)child->removeFromParentAndCleanup(true);
    Ref<CheckpointObject> origin;if(!startPosOrigin)origin=m_runStart;
    if(!startPosOrigin&&!origin&&macro.first>0&&m_optimizeOrigin.checkpoint&&m_optimizeOrigin.frame==macro.first)origin=m_optimizeOrigin.checkpoint;
    // With no matching practice origin, native reset uses the level start or
    // native StartPos. Do not use any later measurement checkpoint as origin.
    layer->m_checkpointArray->removeAllObjects();if(origin)layer->m_checkpointArray->addObject(origin.data());
    m_endpointTime.reset();m_cbfPending.clear();m_cbfBoundaryInputs.clear();m_evidence={};m_completion.reset();m_simulatingTick=false;m_inTick=false;
    layer->m_queuedButtons.clear();layer->m_hasCompletedLevel=false;layer->m_levelEndAnimationStarted=false;
    auto generation=sessionGeneration();m_loadedPractice=nullptr;m_preparingTask=true;m_internalReset=true;
    if(!origin&&!startPosOrigin)resetWithRandomOrigin();
    else layer->resetLevel();
    m_internalReset=false;
    if(generation==sessionGeneration()&&currentLayer())if(auto cp=m_loadedPractice.lock())checkpointLoaded(layer,cp.data());
    m_preparingTask=false;m_loadedPractice=nullptr;
    if(generation!=sessionGeneration()||!currentLayer())return false;
    restoreCheckpointOrder(layer->m_checkpointArray,*order);
    m_frame=frame();
    if(!startPosOrigin&&m_frame!=macro.first){log::error("FWC recovery needs macro origin f{}, native reset reached f{}",macro.first,m_frame);return false;}
    if(!startPosOrigin)restoreRandomOrigin();
    else startRandomPlayback(m_frame);
    auto states=capturePlayers();
    for(int i=0;!startPosOrigin&&i<2;++i)if(auto* player=i?layer->m_player2:layer->m_player1){
        auto& state=states[i];
        for(int b=1;b<=3;++b){
            bool changed=state.held[b]!=macro.initial[i][b-1];state.held[b]=macro.initial[i][b-1];
            if(changed){if(b==1)state.jumpBuffered=macro.initial[i][0];else if(b==2)state.holdingLeft=macro.initial[i][1];else state.holdingRight=macro.initial[i][2];}
        }
        if(macro.initialButtons)static_cast<ButtonState&>(state)=(*macro.initialButtons)[i];
        restorePlayerInput(player,state);
    }
    layer->m_resumeTimer=0;layer->m_clickBetweenSteps=false;layer->m_clickOnSteps=false;m_warmup=m_cbfEnabled?1:0;m_freshAnchor=false;m_referenceMismatch=false;
    return true;
}
void Engine::recoverInput(){
    // Multi-window CBF can temporarily use a native seed. Keep the ordinary
    // CBF baseline/rebase policy, but do not trust a rebuilt checkpoint that
    // repeats an execution-integrity fault: use fresh origin trials locally.
    bool cbf=profile.config.cbf;
    bool integrity=std::exchange(m_integrityFailure,false);
    auto reason=status;auto key=recoveryKey();auto decision=m_recoveryBudget.next(key,cbf,integrity);
    if(integrity){
        if(decision==RecoveryBudget::Stop){stop("Trial integrity remains inconsistent on fresh origin trials; unfinished window discarded, completed results kept: "+status);return;}
        if(cbf)m_cbfRebuilt.insert(recoveryKey());
    }else if(cbf){
        if(m_cbfRebuilt.contains(recoveryKey())){
            if(m_phase==Phase::Baseline||m_phase==Phase::CbfRebase||(m_phase==Phase::Refine&&m_iterations==-3)){nextCbfReference();return;}
            stop("CBF playback remains inconsistent after rebuilding the checkpoint: "+status);return;
        }
        m_cbfRebuilt.insert(recoveryKey());
    }
    if(decision==RecoveryBudget::Stop){stop("Checkpoint/origin playback remains inconsistent after rebuilding: "+reason);return;}
    if(decision==RecoveryBudget::OriginTrials){m_originTrialsKey=key;m_prefixAudit.reset();}
    log::warn("FWC recovering input #{} at boundary f{}: {}; {}",m_input+1,m_anchorFrame,reason,decision==RecoveryBudget::OriginTrials?"fresh origin prefix before every trial":"rebuild one checkpoint from origin");
    if(m_cbfTrace.is_open())writeCbfTrace(matjson::makeObject({{"event","checkpoint-rebuild-requested"},{"index",m_input},{"input-number",m_input+1},{"reason",reason},{"anchor",m_anchorFrame},{"reference",m_cbfCenters.empty()?0:m_cbfCenters[m_input]},{"origin-trials",decision==RecoveryBudget::OriginTrials}}));
    if(m_optimize){
        macro=m_optimize->committed;
        auto& steps=m_optimize->trace["steps"];
        if(m_optimize->stage==OptimizeTask::Stage::Pair&&!steps.asArray().unwrap().empty()){
            auto& entry=steps[steps.asArray().unwrap().size()-1];
            if(!entry.contains("restarts"))entry["restarts"]=matjson::Value::array();
            auto restart=matjson::makeObject({{"reason",reason},{"origin-trials",decision==RecoveryBudget::OriginTrials}});
            if(entry.contains("result"))restart["discarded-result"]=entry["result"];
            entry["restarts"].push(restart);
            entry.erase("result");entry["phase"]="rebuilding-checkpoint";m_optimize->pendingStep.reset();m_optimize->firstPlan.reset();m_optimize->firstMask.clear();
        }
    }
    m_integer.reset();m_continuous.reset();m_pairPlan.reset();m_work={};m_work.index=m_input;m_refined.clear();
    m_referencePath.clear();m_prefixTrial.reset();m_pairPath.clear();m_pairPathCursor=0;m_pairPathChanged=false;
    auto saved=save();if(!saved){stop(saved.unwrapErr());return;}
    setCbf(cbfSeedEnabled());
    if(!rewindMeasurementStart()){stop("Could not return to the macro's recorded origin; restore its start checkpoint/StartPos and Run again");return;}
    m_rebuilding=true;m_phase=Phase::Advance;m_offset=0;m_variant=0;m_pairY=0;m_action=Action::None;buildSchedule(false);
    status=fmt::format("Recover #{}: replaying macro origin f{} -> checkpoint f{}{}",m_input+1,macro.first,m_anchorFrame,decision==RecoveryBudget::OriginTrials?" (fresh prefix for every trial)":"");updateStatus();
}
bool Engine::replayTrialPrefix(){
    m_prefixTrial=PendingTrial{m_phase,m_offset,m_horizon,m_variant,m_pairY};
    if(!rewindMeasurementStart())return false;
    m_rebuilding=true;m_phase=Phase::Advance;m_offset=0;m_variant=0;m_pairY=0;m_action=Action::None;buildSchedule(false);
    status=fmt::format("#{}: rebuilding exact prefix from macro origin before this trial",m_input+1);updateStatus();return true;
}
bool Engine::finishRebuiltAnchor(){
    if(!capture()){stop("Could not capture the rebuilt checkpoint");return true;}
    if(m_optimize&&(m_optimize->stage!=OptimizeTask::Stage::Filtering||m_input==macro.optimization->next)){
        if(m_accurateEntry.checkpoint)m_accurateEntry.checkpoint->release();
        m_accurateEntry=m_anchor;m_accurateEntry.checkpoint->retain();
    }
    m_rebuilding=false;m_freshAnchor=true;
    if(m_prefixTrial){
        auto trial=*m_prefixTrial;m_prefixTrial.reset();m_phase=trial.phase;m_offset=trial.offset;m_horizon=trial.horizon;m_variant=trial.variant;m_pairY=trial.y;
        m_action=Action::Restore;return true;
    }
    log::info("FWC rebuilt checkpoint f{} for input #{} from the current macro origin",m_anchorFrame,m_input+1);
    return false; // restart this input/pair with a fresh +0 control
}
std::string Engine::trialRouteName() const{
    if(m_variant==1)return "click+release shifted";
    if(m_variant>=2)return fmt::format("release search {:+}f",releaseSearchOffset(m_variant-2));
    return macro.inputs[m_input].down?"click only":"release only";
}
void Engine::beginRestoredTrial(){
    m_evidence={};m_completion.reset();m_endpointTime.reset();m_cbfPending.clear();m_cbfBoundaryInputs.clear();m_trialRejected=false;m_targetInputTrace=matjson::Value(nullptr);buildSchedule(true);
    if(pairActive())status=fmt::format("{} | #{} x={:+} y={:+} until f{}",m_optimize?"optimize":"accurate",m_input+1,int(m_offset),m_pairY,m_horizon);
    else {
        auto subject=m_alignment?fmt::format("alignment {}/100 phase {:.2f} | click 1 (input #{})",m_alignment->sample+1,physicsPhase(),m_input+1):fmt::format("input #{} / {}",m_input+1,macro.inputs.size());
        auto reference=m_cbfCenters.empty()?0:m_cbfCenters[m_input];
        status=fmt::format("{}{} | {} {:+.5f}f | {} | ref {:+.3f} until f{}",m_comparisonPass?"comparison | ":m_accurateSeeding?"fast filter | ":"",subject,recordingReference()?"baseline":"probe",m_offset,trialRouteName(),reference,m_horizon);
    }
    traceCbfCheckpoint("trial-start");updateStatus();
}
}
