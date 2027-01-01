#include "Engine.hpp"
#include "CheckpointOrder.hpp"
#include "PairJSON.hpp"
#include "MacroJSON.hpp"
#include <algorithm>
#include <cmath>
#include <chrono>
using namespace geode::prelude;
namespace fwc {
bool Engine::pairActive() const{
    return (m_optimize&&m_optimize->stage==OptimizeTask::Stage::Pair)||(m_accurateRun&&!m_accurateSeeding);
}
InputPair const& Engine::currentPair() const{
    return m_optimize?m_optimize->pair:m_accurateRun->planned.at(m_pairCursor);
}
Result<> Engine::rewindOptimizeOrigin(){
    if(frame()==macro.first)return Ok();
    auto order=retainCheckpointOrder<Ref<CCObject>>(layer->m_checkpointArray);
    if(!order)return Err("Cannot retain the practice checkpoint stack");
    CheckpointObject* origin=nullptr;
    for(auto const& ref:*order)if(auto* point=typeinfo_cast<CheckpointObject*>(ref.data())){
        auto time=point->m_gameState.m_levelTime;
        if(std::isfinite(time)&&std::llround(time*TPS)==macro.first){origin=point;break;}
    }
    // Temporarily choose a matching practice origin, or GD's native StartPos
    // when none exists. Keep every original point retained and restore order.
    layer->m_checkpointArray->removeAllObjects();if(origin)layer->m_checkpointArray->addObject(origin);
    auto generation=sessionGeneration();m_preparingTask=true;m_internalReset=true;
    if(origin)layer->resetLevel();else resetWithRandomOrigin();
    m_internalReset=false;
    if(generation==sessionGeneration()&&currentLayer())if(auto checkpoint=m_loadedPractice.lock())checkpointLoaded(layer,checkpoint.data());
    m_preparingTask=false;m_loadedPractice=nullptr;
    if(generation!=sessionGeneration()||!currentLayer())return Err("Level changed while rewinding optimize");
    restoreCheckpointOrder(layer->m_checkpointArray,*order);
    restoreRandomOrigin();
    if(frame()!=macro.first)return Err("Optimize needs the macro's recorded origin (f{}); restore its checkpoint/StartPos and Run again (current f{})",macro.first,frame());
    return Ok();
}
bool Engine::restoreEntry(){
    if(!m_accurateEntry.checkpoint)return false;
    if(m_optimize&&m_accurateEntry.prefix!=optimizationPrefixKey(macro,m_accurateEntry.frame,levelHash())){
        log::error("FWC rejected stale optimize checkpoint f{}: its executed input prefix changed",m_accurateEntry.frame);return false;
    }
    std::swap(m_anchor,m_accurateEntry);bool restored=restore();std::swap(m_anchor,m_accurateEntry);return restored;
}
bool Engine::restoreOptimizeOrigin(){
    std::swap(m_accurateEntry,m_optimizeOrigin);bool restored=restoreEntry();std::swap(m_accurateEntry,m_optimizeOrigin);return restored;
}
Result<> Engine::beginOptimize(){
    auto hash=macroHash(macro);int radius=profile.config.radius;auto level=levelHash();
    if(!canResumeOptimization(macro,radius,level,hash,DefaultPathDistance)){
        macro.optimization=OptimizationProgress{OptimizationVersion,radius,level,hash,hash,0,false,{},DefaultPathDistance};
    }
    m_optimize=std::make_unique<OptimizeTask>();m_optimize->committed=macro;
    auto stamp=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    static unsigned serial=0;m_optimize->traceId=fmt::format("optimize-{}-{}",stamp,++serial);
    m_optimize->trace=matjson::makeObject({{"format","installb.fwoptimize"},{"version",2},{"run-id",m_optimize->traceId},{"source-macro",selected.filename().string()},{"source-hash",hash},{"measured-level-sha256",level},{"solver-version",SolverVersion},{"completion-policy",CompletionPolicy},{"player-fields",PlayerStateFieldCount},{"mode","optimize"},{"cbf",false},{"F",radius},{"path-distance-limit",DefaultPathDistance},{"committed-at-start",macro.optimization->next},{"finished",false},{"stop-reason",""},{"steps",matjson::Value::array()}});
    m_optimize->trace["horizon-policy"]="min(t_c3,t_c3+y), extended through packed inputs as needed; midpoint validated using its packed schedule";
    m_optimize->trace["optimization-policy"]=OptimizationPolicy;m_optimize->trace["whole-run-validation"]=false;
    m_optimize->trace["endpoint-distance-policy"]=EndpointDistancePolicy;
    m_optimize->trace["baseline-policy"]="fast-first-alive/0,-1,+1/2F";
    auto saved=writeMacro(selected,macro);if(!saved){stop(saved.unwrapErr());return saved;}
    if(!capture()){stop("Could not capture optimize origin");return Err("Could not capture optimize origin");}
    std::swap(m_accurateEntry,m_anchor);
    m_optimizeOrigin=m_accurateEntry;m_optimizeOrigin.checkpoint->retain();
    m_auditReferences=false;m_optimize->stage=OptimizeTask::Stage::Positioning;m_phase=Phase::Advance;
    m_input=macro.optimization->next;m_action=Action::OptimizePosition;
    status=fmt::format("optimize: {} / {} processed; local pair checks, no whole-level validation",macro.optimization->next,macro.inputs.size());
    return Ok();
}
void Engine::positionOptimizeFrontier(){
    macro=m_optimize->committed;m_optimize->stage=OptimizeTask::Stage::Positioning;
    if(m_optimize->restartOrigin){
        m_optimize->restartOrigin=false;
        if(!rewindMeasurementStart()){stop("Cannot replay optimize's new reference from the recorded origin; committed baseline kept");return;}
    }else if(!restoreEntry()){stop("Optimize prefix checkpoint is stale or could not be restored; committed macro kept");return;}
    releaseAnchor();
    try{m_bounds=intervals(macro,macro.optimization->radius);}catch(std::exception const& e){stop(e.what());return;}
    m_input=macro.optimization->next;
    if(m_bounds[m_input].left>0||m_bounds[m_input].right<0){beginOptimizeReference("Current input has no legal +0 reference");return;}
    m_anchorFrame=macro.inputs[m_input].frame+static_cast<Frame>(std::floor(m_bounds[m_input].left));
    if(m_frame>m_anchorFrame){requestRecovery("Optimize prefix checkpoint is after the next boundary; rebuilding from origin");return;}
    m_phase=Phase::Advance;m_offset=0;m_pairY=0;setCbf(false);buildSchedule(false);
    status=fmt::format("optimize #{} / {}: replaying committed prefix f{} -> f{}",m_input+1,macro.inputs.size(),m_frame,m_anchorFrame);updateStatus();
}
void Engine::finishOptimizeFrontier(){
    if(!capture()){stop("Could not capture the committed optimize prefix");return;}
    if(m_accurateEntry.checkpoint)m_accurateEntry.checkpoint->release();
    m_accurateEntry=std::move(m_anchor);m_anchor={};
    log::info("FWC optimize prefix checkpoint f{} ready for #{}; {} earlier committed inputs",m_accurateEntry.frame,macro.optimization->next+1,macro.optimization->next);
    m_action=Action::OptimizeFilter;
}
bool Engine::useOptimizeFrontier(){
    if(!m_accurateEntry.checkpoint||m_frame!=m_accurateEntry.frame||m_anchorFrame!=m_accurateEntry.frame||m_accurateEntry.prefix!=optimizationPrefixKey(macro,m_frame,levelHash()))return false;
    releaseAnchor();m_anchor=m_accurateEntry;m_anchor.checkpoint->retain();return true;
}
void Engine::prepareOptimizeFilter(){
    m_optimize->stage=OptimizeTask::Stage::Filtering;macro=m_optimize->committed;
    if(!restoreEntry()){stop("Optimize origin restore failed; committed macro kept");return;}
    releaseAnchor();
    Config seed{macro.optimization->radius,true,false};
    auto hash=macroHash(macro);
    auto matches=[&](Profile const& data){return data.hash==hash&&data.config==seed&&data.level==levelHash()&&data.solverVersion==SolverVersion&&data.pathDistance.value_or(DefaultPathDistance)==DefaultPathDistance;};
    if(!matches(profile)){
        if(matches(m_optimize->filter))profile=m_optimize->filter;
        else{auto cached=findProfile(macro,seed,levelHash(),DefaultPathDistance);if(!cached){stop(cached.unwrapErr());return;}profile=cached.unwrap().value_or(Profile{seed,hash,{},levelHash()});}
    }
    profile.pathDistance=DefaultPathDistance;
    if(profile.results.empty()){profile.results.resize(macro.inputs.size());for(std::size_t i=0;i<profile.results.size();++i)profile.results[i].index=i;}
    // Classify c1 and at most its next two raw inputs before deciding whether
    // this wide input can be skipped. Eligible inputs retain the old pair scan.
    m_input=macro.optimization->next;m_phase=Phase::Advance;m_offset=0;m_pairY=0;
    int radius=seed.radius;m_preparation=std::async(std::launch::async,[copy=macro,radius]{return intervals(copy,radius);});
    m_action=Action::Prepare;
    status=fmt::format("optimize #{} / {}: fast/SWA filter for current macro",macro.optimization->next+1,macro.inputs.size());updateStatus();
}
void Engine::beginOptimizePair(){
    try{m_optimize->pair=optimizationPair(macro,m_bounds,profile.results,profile.config.radius,macro.optimization->next);}
    catch(std::exception const& error){stop(error.what());return;}
    auto cached=writeProfile(profile,macro);if(!cached){stop(cached.unwrapErr());return;}
    m_optimize->filter=profile;
    int radius=profile.config.radius;profile={Config{radius,true,false,false,true},macroHash(macro),{},levelHash()};
    profile.results.resize(macro.inputs.size());for(std::size_t i=0;i<profile.results.size();++i)profile.results[i].index=i;
    m_optimize->stage=OptimizeTask::Stage::Pair;m_phase=Phase::Advance;
    m_optimize->firstPlan.reset();m_optimize->firstMask.clear();
    m_optimize->midpointSamples.clear();m_optimize->midpointExpected.reset();
    m_optimize->trace["steps"].push(matjson::makeObject({{"input",macro.optimization->next},{"pair",encodePair(m_optimize->pair,macro)},{"phase","baseline"},{"committed",false}}));
    if(!restoreEntry()){stop("Optimize filter finished, but origin restore failed");return;}
    releaseAnchor();m_action=Action::FindInput;refreshMarkers();
}
void Engine::findOptimizeInput(){
    m_input=m_optimize->pair.first;
    m_anchorFrame=macro.inputs[m_input].frame+static_cast<Frame>(std::floor(m_bounds[m_input].left));
    if(m_frame>m_anchorFrame){requestRecovery("Optimize input checkpoint was passed; rebuilding from origin");return;}
    m_phase=Phase::Advance;setCbf(false);buildSchedule(false);
    status=fmt::format("optimize #{} / {} -> {}: advancing to f{}",m_input+1,macro.inputs.size(),currentPair().second?fmt::format("#{}",*currentPair().second+1):"virtual",m_anchorFrame);updateStatus();
}
void Engine::beginOptimizeFirst(){
    m_optimize->firstHorizon=earliestPartnerFrame(macro,currentPair(),m_bounds);
    m_optimize->firstPlan=std::make_unique<IntegerPlan>(m_bounds[currentPair().first],profile.config.radius,false);
    auto& steps=m_optimize->trace["steps"];auto& entry=steps[steps.asArray().unwrap().size()-1];
    entry["phase"]="first-survival";entry["first-horizon"]=m_optimize->firstHorizon;
    nextOptimizeFirst();
}
void Engine::nextOptimizeFirst(){
    while(auto x=m_optimize->firstPlan->next()){
        if(macro.inputs[m_input].frame+*x>=m_optimize->firstHorizon){
            // c2 can execute at the same time as c1 and affect that tick.
            // Only the joint trial can decide whether this row survives.
            m_optimize->firstPlan->accept(true);
            continue;
        }
        m_phase=Phase::OptimizeFirst;launchAccurate(*x,0);m_horizon=double(m_optimize->firstHorizon);
        status=fmt::format("optimize #{}: first input x={:+}; survive to earliest partner f{}",m_input+1,*x,m_horizon);updateStatus();return;
    }
    m_optimize->firstMask.clear();for(int outcome:m_optimize->firstPlan->outcomes)m_optimize->firstMask.push_back(survives(outcome)?1:0);
    auto& steps=m_optimize->trace["steps"];auto& entry=steps[steps.asArray().unwrap().size()-1];
    auto outcomes=matjson::Value::array();for(int outcome:m_optimize->firstPlan->outcomes)outcomes.push(outcome);
    entry["first-survival"]=outcomes;entry["phase"]="conditional-grid";
    auto const& pair=currentPair();m_pairPlan=std::make_unique<AccuratePlan>(m_bounds[pair.first],m_bounds[*pair.second],profile.config.radius,m_optimize->firstMask);
    auto saved=save();if(!saved){stop(saved.unwrapErr());return;}
    m_phase=Phase::AccurateGrid;nextAccurateTrial();
}
void Engine::finishOptimizePair(){
    try{
        auto best=accurateCalc(m_pairPlan->r,profile.config.radius);
        auto const& pair=currentPair();
        if(!best.f1){
            PairMeasurement result{pair,m_pairPlan->r,best,m_optimize->traceId,m_optimize->firstMask,{},true};
            result.rows=m_pairPlan->rows;
            auto& steps=m_optimize->trace["steps"];auto& entry=steps[steps.asArray().unwrap().size()-1];
            entry["phase"]="skipped";entry["reason"]="0-frame joint window";entry["result"]=encodePairResult(result,macro);
            auto candidate=optimizationSkip(m_optimize->committed);
            auto saved=writeMacro(selected,candidate);if(!saved){stop(saved.unwrapErr());return;}
            macro=std::move(candidate);m_optimize->committed=macro;m_pairPlan.reset();
            if(macro.optimization->finished){stop("Optimize finished; last pair had a 0-frame window");return;}
            saved=save();if(!saved){stop(saved.unwrapErr());return;}
            m_action=Action::OptimizePosition;return;
        }
        int offset=optimizationCenter(m_pairPlan->r,profile.config.radius);
        if(best.f1<=0||std::any_of(m_pairPlan->r.begin()+best.left+profile.config.radius,m_pairPlan->r.begin()+best.right+profile.config.radius+1,[](int r){return r<=0;}))throw std::runtime_error("Optimize selected interval contains a zero row; pair discarded");
        m_optimize->pendingStep=OptimizationStep{pair.first,macro.inputs[pair.first].frame,macro.inputs[pair.first].frame+offset,pair.second,pair.third,m_pairPlan->r,best.left,best.right,offset};
        PairMeasurement result{pair,m_pairPlan->r,best,m_optimize->traceId,m_optimize->firstMask,{},true};result.rows=m_pairPlan->rows;
        auto& steps=m_optimize->trace["steps"];auto& entry=steps[steps.asArray().unwrap().size()-1];
        auto evidence=encodePairResult(result,macro);
        evidence["first-survival-mask"]=evidence["x-fast-mask"];evidence.erase("x-fast-mask");evidence.erase("y-fast-mask");
        evidence["x-domain-policy"]="physical survival until earliest legal partner; not the independent fast window";
        entry["result"]=std::move(evidence);entry["midpoint"]=offset;entry["phase"]="midpoint-check";entry["whole-run-validation"]=false;
        if(!pair.second)m_optimize->midpointExpected=m_pairPlan->r[offset+profile.config.radius]>0;
        for(auto const& row:m_pairPlan->rows)if(row.x==offset){int outcome=row.outcomes[profile.config.radius];if(outcome==Alive||outcome==Dead)m_optimize->midpointExpected=outcome==Alive;}
        bool carriesPartner=pair.second&&macro.inputs[pair.first].frame+offset>macro.inputs[*pair.second].frame;
        if(carriesPartner)m_optimize->midpointExpected.reset(); // y=0 row used an independent c2; the committed candidate carries it instead.
        entry["midpoint-carries-partner"]=carriesPartner;
        entry["midpoint-y0-expected"]=m_optimize->midpointExpected?matjson::Value(*m_optimize->midpointExpected):matjson::Value(nullptr);
        std::string counts="[";for(int count:m_pairPlan->r){if(counts.size()>1)counts+=",";counts+=std::to_string(count);}counts+="]";
        log::info("FWC optimize #{} R={} selected [{:+},{:+}] -> ({},{}), midpoint {:+}; pair horizon f{}",pair.first+1,counts,best.left,best.right,best.f1,best.f2,offset,pair.until);
        auto saved=save();if(!saved){stop(saved.unwrapErr());return;}
        m_optimize->midpointSamples.clear();
        m_phase=Phase::OptimizeMidpoint;launchAccurate(offset,0);
    }catch(std::exception const& error){stop(error.what());}
}
void Engine::finishOptimizeMidpoint(){
    auto& steps=m_optimize->trace["steps"];auto& entry=steps[steps.asArray().unwrap().size()-1];entry["midpoint-y0-alive"]=m_result;
    log::info("FWC optimize #{} selected midpoint {:+}, y=0 repeated at f{} (pair horizon f{}): {}",m_input+1,m_optimize->pendingStep->offset,m_frame,currentPair().until,m_result?"ALIVE":"DEAD");
    if(m_offset==0&&m_pairPathChanged){requestRecovery("Optimize selected (0,0) path changed on repeat");return;}
    if(m_optimize->midpointExpected&&m_result!=*m_optimize->midpointExpected){requestRecovery("Optimize selected (x,0) changed on repeat");return;}
    if(!m_result){stop("Optimize selected midpoint needs a shifted partner (y=0 is dead); committed macro kept");return;}
    commitOptimizeMidpoint();
}
void Engine::commitOptimizeMidpoint(){
    Macro candidate;
    auto step=*m_optimize->pendingStep;
    try{
        candidate=optimizationCandidate(m_optimize->committed,step.input,step.offset,profile.config.radius);
        step.packed=packedTimingChanges(m_optimize->committed,candidate,step.input);
        bool revision=candidate.level!=levelHash();
        if(revision)for(auto& event:candidate.inputs)event.reference.reset();
        candidate.level=levelHash();
        if(step.offset||revision)for(auto const& [index,sample]:m_optimize->midpointSamples){
            candidate.inputs[index].x=sample.x;candidate.inputs[index].y=sample.y;candidate.inputs[index].reference=sample.reference;
        }
        candidate=optimizationCommit(std::move(candidate),step);
        candidate.optimization->workingHash=macroHash(candidate);
    }catch(std::exception const& error){stop(error.what());return;}
    auto saved=writeMacro(selected,candidate);if(!saved){stop("Optimize commit failed: "+saved.unwrapErr());return;}
    macro=std::move(candidate);m_optimize->committed=macro;
    auto& steps=m_optimize->trace["steps"];auto& entry=steps[steps.asArray().unwrap().size()-1];entry["phase"]="committed";entry["committed"]=true;entry["validation"]="pair-horizon-only";
    entry["packed-shifts"]=encodePackedShifts(step.packed);
    log::info("FWC optimize committed #{} locally: f{} -> f{}, interval [{:+},{:+}], offset {:+}; whole-level validation OFF",step.input+1,step.before,step.after,step.left,step.right,step.offset);
    m_optimize->pendingStep.reset();m_optimize->midpointSamples.clear();m_pairPlan.reset();
    profile={Config{macro.optimization->radius,true,false,false,true},macro.optimization->workingHash,{},levelHash()};
    auto trace=save();if(!trace){stop(trace.unwrapErr());return;}
    if(macro.optimization->finished){stop("Optimize finished: eligible inputs centered, wide inputs skipped; whole-level validation OFF");return;}
    m_action=Action::OptimizePosition;
}
void Engine::skipOptimizeInputs(){
    auto candidate=m_optimize->committed;std::vector<std::size_t> skipped;
    try{
        while(!candidate.optimization->finished){
            auto input=candidate.optimization->next;
            if(optimizationChoice(candidate,m_bounds,profile.results,profile.config.radius,input).action!=OptimizationAction::Skip)break;
            skipped.push_back(input);candidate=optimizationSkip(std::move(candidate));
        }
    }catch(std::exception const& error){stop(error.what());return;}
    if(skipped.empty()){stop("Optimize skip decision did not advance progress");return;}
    candidate.optimization->workingHash=macroHash(candidate);
    auto saved=writeMacro(selected,candidate);if(!saved){stop(saved.unwrapErr());return;}
    macro=std::move(candidate);m_optimize->committed=macro;m_optimize->filter=profile;
    for(auto input:skipped)m_optimize->trace["steps"].push(matjson::makeObject({{"input",input},{"phase","skipped"},{"committed",true},{"skipped",true},{"reason","wide; neither of the next two raw inputs is <=F"},{"frame",macro.inputs[input].frame}}));
    log::info("FWC optimize skipped {} wide inputs #{}..#{} without changing their timing",skipped.size(),skipped.front()+1,skipped.back()+1);
    auto trace=save();if(!trace){stop(trace.unwrapErr());return;}
    if(macro.optimization->finished){stop("Optimize finished: eligible inputs centered, wide inputs skipped; whole-level validation OFF");return;}
    m_action=Action::OptimizePosition;
}
}
