#include "Engine.hpp"
#include "MacroJSON.hpp"
#include <cmath>
using namespace geode::prelude;
namespace fwc {
void Engine::beginOptimizeReference(std::string const& reason){
    if(!m_optimize||m_input>=macro.inputs.size()||m_input<m_optimize->committed.optimization->next){stop("Missing or already processed optimize input for reference search");return;}
    auto saved=save();if(!saved){stop(saved.unwrapErr());return;}
    macro=m_optimize->committed;
    auto bounds=optimizationReferenceBounds(macro,m_input,macro.optimization->radius);
    if(bounds.lo>bounds.hi){stop(fmt::format("Optimize #{}: no reference inside +/-2F and the recording; committed work kept",m_input+1));return;}
    m_optimize->referenceInput=m_input;
    m_optimize->referenceSearch=std::make_unique<OptimizeReferenceSearch>(bounds,macro.optimization->radius);
    m_optimize->stage=OptimizeTask::Stage::Rebasing;m_optimize->pendingStep.reset();m_optimize->firstPlan.reset();m_optimize->firstMask.clear();
    m_integer.reset();m_continuous.reset();m_pairPlan.reset();m_work={};m_refined.clear();m_comparisonPass=false;
    m_referencePath.clear();m_prefixTrial.reset();m_pairPath.clear();m_pairPathCursor=0;m_pairPathChanged=false;
    if(!m_optimize->trace.contains("reference-searches"))m_optimize->trace["reference-searches"]=matjson::Value::array();
    m_optimize->trace["reference-searches"].push(matjson::makeObject({{"input",m_input},{"frontier",macro.optimization->next},{"base-frame",macro.inputs[m_input].frame},{"reason",reason},{"lo",bounds.lo},{"hi",bounds.hi},{"accepted",false},{"trials",matjson::Value::array()}}));
    log::info("FWC optimize #{} reference search after {}: 0,-1,+1,... within [{:+},{:+}], fast standard",m_input+1,reason,bounds.lo,bounds.hi);
    m_action=Action::OptimizeRebasePosition;
}
void Engine::positionOptimizeReference(){
    macro=m_optimize->committed;m_input=m_optimize->referenceInput;
    if(!rewindMeasurementStart()){stop("Cannot replay optimize reference search from the recorded origin; committed work kept");return;}
    m_bounds=intervals(macro,macro.optimization->radius);
    for(std::size_t i=0;i<m_bounds.size();++i){auto effective=m_bounds[i].effective;m_bounds[i]=optimizationReferenceBounds(macro,i,macro.optimization->radius);m_bounds[i].effective=effective;}
    m_anchorFrame=macro.inputs[m_input].frame+m_bounds[m_input].lo;
    m_rebuilding=true;m_freshAnchor=false;m_phase=Phase::Advance;m_offset=0;m_variant=0;m_pairY=0;setCbf(false);buildSchedule(false);
    status=fmt::format("optimize #{}: replay origin to widened reference checkpoint f{}",m_input+1,m_anchorFrame);updateStatus();
}
void Engine::nextOptimizeReference(){
    auto offset=m_optimize->referenceSearch->next();
    if(!offset){
        auto saved=save();if(!saved){stop(saved.unwrapErr());return;}
        stop(fmt::format("Optimize #{}: no reproducible fast survivor at 0,-1,+1,... inside +/-2F and the recording; committed work kept",m_input+1));return;
    }
    m_phase=Phase::OptimizeRebase;launch(*offset);
    status=fmt::format("optimize #{}: reference {:+}f (max +/-{}), original fast rule",m_input+1,*offset,2*macro.optimization->radius);updateStatus();
}
void Engine::finishOptimizeReference(){
    auto& searches=m_optimize->trace["reference-searches"];auto& entry=searches[searches.asArray().unwrap().size()-1];
    entry["trials"].push(matjson::makeObject({{"offset",m_offset},{"variant",m_variant},{"horizon",m_horizon},{"frame",m_frame},{"alive",m_result},{"collision",m_evidence.collision},{"target-dispatched",m_evidence.targetDispatched}}));
    log::info("FWC optimize #{} reference {:+}f variant {} to f{}: {}",m_input+1,int(m_offset),m_variant,m_horizon,m_result?"ALIVE":"DEAD");
    if(!m_result){
        if(m_variant==0&&m_offset!=0&&macro.inputs[m_input].down&&nextKind(macro,m_input,false)){launch(m_offset,1);return;}
        m_optimize->referenceSearch->reject();nextOptimizeReference();return;
    }
    Macro candidate;
    try{
        candidate=optimizationRebase(m_optimize->committed,m_input,int(m_offset),m_variant==1);
        if(candidate.level!=levelHash())for(auto& event:candidate.inputs)event.reference.reset();
        candidate.level=levelHash();candidate.optimization->workingHash=macroHash(candidate);
    }catch(std::exception const& error){stop(error.what());return;}
    auto identity=fmt::format("{}:{}:{}",candidate.optimization->workingHash,m_input,candidate.optimization->next);
    if(m_optimize->acceptedReferences.contains(identity)){
        entry["trials"][entry["trials"].asArray().unwrap().size()-1]["already-adopted"]=true;
        log::warn("FWC optimize #{} already adopted this reference but its rebuilt +0 failed; trying the next offset",m_input+1);
        m_optimize->referenceSearch->reject();nextOptimizeReference();return;
    }
    auto saved=writeMacro(selected,candidate);if(!saved){stop("Optimize reference save failed: "+saved.unwrapErr());return;}
    m_optimize->acceptedReferences.insert(identity);
    entry["accepted"]=true;entry["offset"]=m_offset;entry["linked-release"]=m_variant==1;entry["new-frame"]=candidate.inputs[m_input].frame;entry["working-hash"]=candidate.optimization->workingHash;
    entry["packed-shifts"]=encodePackedShifts(candidate.optimization->rebases.back().packed);
    log::info("FWC optimize #{} adopted reference f{} -> f{}; linked release {}; processed frontier remains #{}",m_input+1,macro.inputs[m_input].frame,candidate.inputs[m_input].frame,m_variant==1,candidate.optimization->next+1);
    macro=std::move(candidate);m_optimize->committed=macro;m_optimize->filter={};m_optimize->referenceSearch.reset();m_optimize->restartOrigin=true;
    profile={Config{macro.optimization->radius,true,false,false,true},macro.optimization->workingHash,{},levelHash()};
    m_referencePath.clear();m_prefixTrial.reset();m_rebuilding=false;m_originTrialsKey.clear();m_recoveryBudget.clear();
    saved=save();if(!saved){stop(saved.unwrapErr());return;}
    m_action=Action::OptimizePosition;
}
}
