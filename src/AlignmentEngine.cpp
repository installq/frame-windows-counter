#include "Engine.hpp"
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/utils/string.hpp>
#include <algorithm>
#include <chrono>
using namespace geode::prelude;
namespace fwc {
namespace {
void applyButtonsForAlignment(PlayerObject* p,ButtonState const& s){
    p->m_jumpBuffered=s.jumpBuffered;p->m_stateRingJump=s.ringJump;p->m_wasJumpBuffered=s.wasJumpBuffered;
    p->m_wasRobotJump=s.wasRobotJump;p->m_stateJumpBuffered=s.stateJumpBuffered;p->m_statePreJump=s.ringJump2;
    p->m_holdingLeft=s.holdingLeft;p->m_holdingRight=s.holdingRight;p->m_leftPressedFirst=s.leftPressedFirst;
}
class AlignmentResults : public Popup {
    bool init(std::vector<std::string> const& rows){
        if(!Popup::init(360,250))return false;
        setTitle("Alignment results");
        auto win=CCDirector::sharedDirector()->getWinSize();m_mainLayer->setScale(std::min({1.f,(win.width-20)/360.f,(win.height-20)/250.f}));
        auto* scroll=ScrollLayer::create({320,180});
        // Match the panel's lower-left coordinates, including its clip region.
        scroll->setAnchorPoint({0,0});
        scroll->setPosition({20,28});
        m_mainLayer->addChild(scroll);
        auto* content=scroll->m_contentLayer;float height=std::max(180.f,float(rows.size())*18);
        content->setContentSize({320,height});
        for(std::size_t i=0;i<rows.size();++i){
            auto* label=CCLabelBMFont::create(rows[i].c_str(),"chatFont.fnt");label->setAnchorPoint({0,.5f});
            label->setPosition({4,height-10-float(i)*18});label->limitLabelWidth(312,.55f,.25f);content->addChild(label);
        }
        scroll->scrollToTop();return true;
    }
public:
    static AlignmentResults* create(std::vector<std::string> const& rows){auto* p=new AlignmentResults;if(p->init(rows)){p->autorelease();return p;}delete p;return nullptr;}
};
}
double Engine::schedulerStepFrames() const{
    return m_alignment&&m_phase==Phase::AlignmentPosition&&!m_cbfPrimingTick?alignmentPhase(m_alignment->sample):1.;
}
double Engine::alignmentModifiedDelta(double native){
    if(!m_alignment||m_phase!=Phase::AlignmentPosition||!m_simulatingTick||m_cbfPrimingTick)return native;
    // Native getModifiedDelta quantizes the short initial interval to 0 or 1
    // tick. Replace that one result before CBF builds its queue. Subsequent
    // intervals are ordinary 1/240 s steps on the new grid, not 24000 TPS.
    layer->m_extraDelta=0;
    return schedulerStepFrames()/TPS*std::min(1.f,layer->m_gameState.m_timeWarp);
}
Result<> Engine::startAlignment(bool debugStart){
    if(!alignmentFirstClick(macro,macro.first))return Err("Alignment needs a macro containing a click");
    auto bridge=m_cbfRecording.connect();if(!bridge)return Err("Cannot verify CBF alignment: {}",bridge.unwrapErr());
    bool startPosOrigin=layer->m_startPosObject!=nullptr;
    Frame nativeOrigin=frame();
    if(startPosOrigin){
        // Restart the native StartPos, excluding practice points, rather than
        // trying to reconstruct the level's global frame-zero trajectory.
        m_runStart=nullptr;m_startSeed.reset();
        if(!rewindMeasurementStart(true))return Err("Cannot reset this level to its native StartPos");
        nativeOrigin=frame();
    }
    auto originFrame=alignmentOriginFrame(macro.first,nativeOrigin,startPosOrigin);
    auto click=alignmentFirstClick(macro,originFrame);
    if(!click||inputTime(macro.inputs[*click],true)>=macro.last)return Err("No macro click remains after this StartPos origin");
    auto first=macro.inputs.begin()+*click;
    if(inputTime(*first,true)<originFrame+.99)return Err("Record at least one frame before the first click after the experiment origin so all 100 phases can precede it");
    if(auto setup=configure(true);!setup)return setup;
    if(!layer->m_isPracticeMode)layer->togglePracticeMode(true);
    auto task=std::make_unique<AlignmentTask>();task->previous=profile;task->previousExplicit=m_profileExplicitlyLoaded;
    auto stamp=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    task->id=fmt::format("alignment-{}",stamp);task->time=frame();task->originFrame=originFrame;
    m_alignment=std::move(task);
    auto radius=measurementRadius();
    profile={Config{radius,true,true},macroHash(macro),{},levelHash()};profile.pathDistance=DefaultPathDistance;
    profile.config.bisectionSteps=int(Mod::get()->getSettingValue<int64_t>("cbf-bisection-steps"));
    profile.results.resize(macro.inputs.size());for(std::size_t i=0;i<profile.results.size();++i)profile.results[i].index=i;
    m_profileExplicitlyLoaded=false;
    m_input=*click;m_frame=frame();m_anchorFrame=originFrame;
    m_bounds=intervals(macro,radius,true);m_sourceBounds=m_bounds;m_cbfCenters.assign(macro.inputs.size(),0);
    m_cbfRebuilt.clear();m_cbfCheckpointGate.reset(false);m_cbfReferenceSearch.reset();m_comparisonPass=false;
    m_prefixAudit.reset();m_integrityFailure=false;m_auditReferences=false;m_referenceMismatch=false;
    m_referencePath.clear();m_prefixTrial.reset();m_recoveryBudget.clear();m_originTrialsKey.clear();
    m_rebuilding=false;m_freshAnchor=false;m_runStart=nullptr;m_startSeed.reset();
    if(m_frame==macro.first)m_startSeed=GameToolbox::getfast_srand();
    if(!startPosOrigin&&macro.first>0)for(auto* point:CCArrayExt<CheckpointObject*>(layer->m_checkpointArray))
        if(point&&std::llround(point->m_gameState.m_levelTime*TPS)==macro.first){m_runStart=point;break;}
    running=true;replaying=false;debug=debugStart||Mod::get()->getSettingValue<bool>("debug");
    m_progressiveReplayMarkers=false;m_replayStatistics.reset(0);
    m_evidence={};m_completion.reset();m_simulatingTick=false;m_inTick=false;
    m_alignment->data=matjson::makeObject({{"format","installb.fwalignment"},{"version",1},{"solver-version",SolverVersion},{"completion-policy",CompletionPolicy},{"macro-sha256",profile.hash},{"macro-name",macro.name},{"source-cbf",macro.cbf},{"macro-first",macro.first},{"measured-level-sha256",profile.level},{"input-index",m_input},{"input-time",inputTime(*first,true)},{"F",radius},{"tps",240},{"samples-requested",AlignmentSamples},{"phase-first",0.},{"phase-step",.01},{"grouping","round raw FW to one decimal; >F, checkpoint-censored and no-survivor are separate"},{"finished",false},{"samples",matjson::Value::array()},{"histogram",matjson::Value::array()},{"endpoint-reference-policy",EndpointReferencePolicy},{"cbf-timestamp-policy",CbfTimestampPolicy},{"cbf-bisection-steps",profile.config.bisectionSteps},{"cbf-boundary-guard",cbfBoundaryGuard(profile.config.bisectionSteps)}});
    if(!startPosOrigin&&m_frame!=macro.first&&!rewindMeasurementStart()){stop("Alignment could not return to this macro's origin; restore its StartPos/start checkpoint");return Err("Alignment needs the macro's recorded origin");}
    m_frame=m_tickFrame=originFrame;m_alignment->time=double(originFrame);
    m_alignment->data["origin-kind"]=startPosOrigin?"native StartPos":"recorded macro origin";
    m_alignment->data["endpoint-distance-policy"]=EndpointDistancePolicy;
    m_alignment->data["origin-frame"]=originFrame;
    m_alignment->data["native-origin-time"]=layer->m_gameState.m_levelTime*TPS;
    m_alignment->data["input-relative-frame"]=inputTime(*first,true)-originFrame;
    // Match source holding at the origin without generating another press.
    auto holding=holdingBefore(macro,originFrame);
    for(int p=0;p<2;++p)if(auto* player=p?layer->m_player2:layer->m_player1){
        for(int b=1;b<=3;++b)player->m_holdingButtons[b]=holding[p][b-1];
        if(originFrame==macro.first&&macro.initialButtons)applyButtonsForAlignment(player,(*macro.initialButtons)[p]);
        else player->m_jumpBuffered=holding[p][0];
    }
    m_phase=Phase::Advance;
    if(!capture()){stop("Alignment could not capture its full origin checkpoint");return Err("Cannot create alignment origin checkpoint");}
    m_alignment->origin=m_anchor;m_alignment->origin.checkpoint->retain();releaseAnchor();
    m_horizon=macro.last;m_action=Action::AlignmentNext;
    startCbfTrace();writeCbfTrace(matjson::makeObject({{"event","alignment-origin"},{"kind",startPosOrigin?"native StartPos":"recorded macro origin"},{"origin-frame",originFrame},{"native-origin-time",layer->m_gameState.m_levelTime*TPS},{"input-number",m_input+1},{"input-relative-frame",inputTime(*first,true)-originFrame}}));
    status=startPosOrigin?"Alignment: StartPos is local origin; preparing 100 phases":"Alignment: preparing 100 real physics-grid phases";updateStatus();return Ok();
}
void Engine::nextAlignment(){
    if(!m_alignment)return;
    if(m_alignment->sample==AlignmentSamples){m_alignment->finished=true;m_alignment->data["finished"]=true;stop("Alignment complete: 100 phase samples saved");return;}
    releaseAnchor();m_anchor=m_alignment->origin;m_anchor.checkpoint->retain();
    if(!restore()){stop("Alignment origin snapshot could not be restored");return;}
    releaseAnchor();m_alignment->time=double(m_alignment->originFrame);m_frame=m_alignment->originFrame;
    m_alignment->referenceSearch.reset();
    m_alignment->partialPhysicsSeen=false;m_alignment->partialPhysicsDelta=0;
    m_cbfCenters.assign(macro.inputs.size(),0);m_bounds=m_sourceBounds;
    m_referencePath.clear();m_prefixTrial.reset();m_prefixAudit.reset();
    m_evidence={};m_completion.reset();m_endpointTime.reset();m_trialRejected=false;
    m_horizon=macro.last;m_offset=0;m_variant=0;
    if(m_alignment->sample==0){m_action=Action::AlignmentAnchored;return;}
    m_phase=Phase::AlignmentPosition;buildSchedule(false);
    status=fmt::format("Alignment {}/100: placing checkpoint at origin +{:.2f}f",m_alignment->sample+1,alignmentPhase(m_alignment->sample));updateStatus();
}
void Engine::anchorAlignment(){
    if(!capture()){stop("Alignment phase checkpoint could not be captured");return;}
    auto& bounds=m_bounds.at(m_input);bounds.left=std::max(bounds.left,physicsTime()-inputTime(macro.inputs[m_input],true));
    bounds.lo=int(std::ceil(bounds.left));
    m_work={};m_work.index=m_input;m_freshAnchor=false;m_phase=Phase::Baseline;
    if(bounds.left>0){m_result=false;alignmentTrialDone();return;}
    launch(0);
}
void Engine::alignmentTrialDone(){
    if(m_phase==Phase::AlignmentPosition){stop("Alignment phase prefix failed before its checkpoint");return;}
    if(m_phase==Phase::Baseline){
        if(!m_result){
            if(!m_alignment->referenceSearch)m_alignment->referenceSearch=std::make_unique<CbfReferenceSearch>(m_bounds[m_input]);
            auto center=m_alignment->referenceSearch->next();
            if(!center){m_work.windows.clear();commitAlignment(false);return;}
            m_cbfCenters[m_input]=*center;
            auto domain=m_sourceBounds[m_input];domain.left=std::max(domain.left,m_anchor.tickTime-inputTime(macro.inputs[m_input],true));
            m_bounds[m_input]=referenceBounds(domain,*center,profile.config.radius);
            m_referencePath.clear();m_prefixAudit.reset();launch(0);return;
        }
        m_work.referenceOffset=m_cbfCenters[m_input];
        m_continuous=std::make_unique<ContinuousPlan>(m_bounds[m_input],profile.config.radius,profile.config.bisectionSteps);
        m_phase=Phase::CbfSingle;nextContinuous();return;
    }
    if(m_phase!=Phase::CbfSingle){stop("Unexpected alignment measurement phase");return;}
    if(shouldTryLinkedRelease()){launch(m_offset,1);return;}
    consume(m_result);
}
void Engine::commitAlignment(bool ignored){
    auto& task=*m_alignment;
    auto windows=matjson::Value::array();for(auto const& w:m_work.windows)windows.push(matjson::makeObject({{"left",w.left},{"right",w.right},{"width",w.width},{"open-left",w.openLeft},{"open-right",w.openRight}}));
    bool censored=m_continuous&&m_continuous->progress().endpointAlive[0]&&m_bounds[m_input].left>std::max(-double(profile.config.radius),m_sourceBounds[m_input].left-m_cbfCenters[m_input])+1e-9;
    auto row=matjson::makeObject({{"phase",alignmentPhase(task.sample)},{"checkpoint-time",m_anchor.tickTime},{"native-checkpoint-time",m_anchor.level.state.m_levelTime*TPS},{"native-phase-advance",(m_anchor.level.state.m_levelTime-task.origin.level.state.m_levelTime)*TPS},{"partial-physics-delta",task.partialPhysicsDelta},{"extra-delta",m_anchor.extraDelta},{"reference-offset",m_cbfCenters[m_input]},{"left-bound",m_bounds[m_input].left},{"right-bound",m_bounds[m_input].right},{"checkpoint-censored-left",censored},{"ignored",ignored},{"windows",windows},{"outcomes",m_work.outcomes}});
    std::string label;
    if(ignored){++task.wide;label=">F";row["width"]=nullptr;}
    else if(m_work.windows.empty()){++task.dead;label="0.0";row["width"]=0.;}
    else {auto width=m_work.windows.front().width;++(censored?task.censoredHistogram:task.histogram)[alignmentDisplayKey(width)];row["width"]=width;label=fmt::format("{}{:.1f}",censored?">=":"",std::floor(width*10+.5)/10.);}
    row["label"]=label;task.data["samples"].push(row);
    task.data["samples-completed"]=task.sample+1;
    auto histogram=matjson::Value::array();for(auto const& [key,count]:task.histogram)histogram.push(matjson::makeObject({{"width",key/10.},{"count",count}}));
    task.data["histogram"]=histogram;task.data["wide-count"]=task.wide;task.data["no-survivor-count"]=task.dead;
    auto censoredCounts=matjson::Value::array();for(auto const& [key,count]:task.censoredHistogram)censoredCounts.push(matjson::makeObject({{"minimum-width",key/10.},{"count",count}}));task.data["checkpoint-censored-histogram"]=censoredCounts;
    auto saved=writeAlignmentTrace(task.id,task.data);if(!saved){stop(saved.unwrapErr());return;}
    log::info("FWC alignment phase {:.2f}: {} (input #{}, anchor {:.8f})",alignmentPhase(task.sample),label,m_input+1,m_anchor.tickTime);
    ++task.sample;m_continuous.reset();m_phase=Phase::Advance;m_action=Action::AlignmentNext;
    status=fmt::format("Alignment {}/100 saved: {}f",task.sample,label);updateStatus();
}
void Engine::finishAlignmentTask(){
    if(!m_alignment)return;
    std::vector<std::string> rows;
    rows.push_back(fmt::format("{} / 100 phases; first click (input #{})",m_alignment->sample,m_input+1));
    for(auto const& [key,count]:m_alignment->histogram)rows.push_back(fmt::format("{:.1f}f : {}",key/10.,count));
    for(auto const& [key,count]:m_alignment->censoredHistogram)rows.push_back(fmt::format(">={:.1f}f : {} (checkpoint limit)",key/10.,count));
    if(m_alignment->wide)rows.push_back(fmt::format(">F : {}",m_alignment->wide));
    if(m_alignment->dead)rows.push_back(fmt::format("0.0f (no survivor) : {}",m_alignment->dead));
    rows.push_back("Full precision + all phases saved in alignment folder.");
    bool show=m_alignment->finished&&currentLayer();
    profile=std::move(m_alignment->previous);m_profileExplicitlyLoaded=m_alignment->previousExplicit;
    if(m_alignment->origin.checkpoint)m_alignment->origin.checkpoint->release();
    m_alignment.reset();
    if(show)if(auto* popup=AlignmentResults::create(rows))popup->show();
}
}
