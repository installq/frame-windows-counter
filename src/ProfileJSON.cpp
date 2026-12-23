#include "ProfileJSON.hpp"
#include "PairJSON.hpp"
#include "CbfTiming.hpp"
#include "DashRotation.hpp"
#include "CompletionGate.hpp"
#include <cmath>
#include <set>
#include <stdexcept>
#include <type_traits>
namespace fwc {
namespace {
template<class T> T field(matjson::Value const& j, char const* key) {
    if constexpr(std::is_same_v<T,std::vector<int>>){
        auto rows=j[key].asArray();if(!rows)throw std::runtime_error(std::string("Invalid or missing field: ")+key);
        std::vector<int> values;for(auto const& row:rows.unwrap()){
            auto value=row.as<int>();if(!value)throw std::runtime_error(std::string("Invalid integer in field: ")+key);
            values.push_back(value.unwrap());
        }return values;
    }else{
        auto r=j[key].as<T>();
        if(!r) throw std::runtime_error(std::string("Invalid or missing field: ")+key);
        return r.unwrap();
    }
}
matjson::Value encodeComparison(ReleaseComparison const& c){
    auto windows=matjson::Value::array(),outcomes=matjson::Value::array();
    for(auto const& w:c.windows)windows.push(matjson::makeObject({{"left",w.left},{"right",w.right},{"width",w.width},{"open-left",w.openLeft},{"open-right",w.openRight},{"original",w.original}}));
    for(int outcome:c.outcomes)outcomes.push(outcome);
    return matjson::makeObject({{"ignored",c.ignored},{"outcomes",outcomes},{"windows",windows}});
}
ReleaseComparison decodeComparison(matjson::Value const& j,Bounds const& bounds,Config const& config){
    ReleaseComparison c;c.ignored=field<bool>(j,"ignored");c.outcomes=field<std::vector<int>>(j,"outcomes");
    int F=config.radius;
    if((c.ignored&&!config.swa)||c.outcomes.size()!=std::size_t(2*F+1)||c.outcomes[F]!=Alive)throw std::runtime_error("Invalid release comparison baseline or outcomes");
    for(int x=-F;x<=F;++x){
        int value=c.outcomes[x+F];bool outside=x<bounds.lo||x>bounds.hi;
        if(value<Outside||value>InferredAlive||(outside&&value!=Outside)||(!outside&&(value==Outside||(!c.ignored&&value==Unknown)))||(!config.swa&&(value==InferredDead||value==InferredAlive)))throw std::runtime_error("Invalid release comparison outcome");
    }
    double previous=-INFINITY;
    for(auto const& row:field<std::vector<matjson::Value>>(j,"windows")){
        Window w{field<double>(row,"left"),field<double>(row,"right"),field<double>(row,"width"),field<bool>(row,"open-left"),field<bool>(row,"open-right"),field<bool>(row,"original")};
        if(!std::isfinite(w.left)||!std::isfinite(w.right)||!std::isfinite(w.width)||w.left>w.right||w.width<0||w.left<bounds.left-1e-6||w.right>bounds.right+1e-6||w.left<previous||std::abs(w.width-(w.right-w.left+(config.cbf?0.:1.)))>1e-6||w.original!=(w.left<=0&&w.right>=0)||(w.openLeft&&std::abs(w.left+F)>1e-6)||(w.openRight&&std::abs(w.right-F)>1e-6))throw std::runtime_error("Invalid release comparison window");
        c.windows.push_back(w);previous=w.right;
    }
    return c;
}
}
matjson::Value encodeProfile(Profile const& p,Macro const& macro,double defaultDistance){
    if(p.config.optimize)throw std::invalid_argument("Optimize progress belongs to the macro, not a frame-window profile");
    auto rows=matjson::Value::array(),pendingReferences=matjson::Value::array();
    for(auto const& m:p.results){
        if(!m.complete){
            if(p.config.cbf&&m.referenceOffset!=0)pendingReferences.push(matjson::makeObject({{"index",m.index},{"reference-offset",m.referenceOffset}}));
            continue;
        }
        auto windows=matjson::Value::array(),outcomes=matjson::Value::array();
        for(auto const& w:m.windows)windows.push(matjson::makeObject({{"left",w.left},{"right",w.right},{"width",w.width},{"open-left",w.openLeft},{"open-right",w.openRight},{"original",w.original}}));
        for(auto value:m.outcomes)outcomes.push(value);
        auto const& e=macro.inputs.at(m.index);
        auto row=matjson::makeObject({{"index",m.index},{"frame",e.frame},{"down",e.down},{"button",e.button},{"player2",e.player2},{"x",m.hasPosition?m.x:e.x},{"y",m.hasPosition?m.y:e.y},{"ignored",m.ignored},{"outcomes",outcomes},{"windows",windows},{"display-override",m.display}});
        if(!m.customLabel.empty())row["text-override"]=m.customLabel;
        if(macro.version>=4)row["frame-fraction"]=e.fraction;
        if(m.accurateWidth)row["accurate-width"]=*m.accurateWidth;
        if(m.referenceOffset!=0)row["reference-offset"]=m.referenceOffset;
        if(m.releaseComparison)row["release-comparison"]=encodeComparison(*m.releaseComparison);
        rows.push(row);
    }
    auto j=matjson::makeObject({{"format","installb.fww"},{"version",1},{"solver-version",p.solverVersion},{"macro-sha256",p.hash},{"measured-level-sha256",p.level.empty()?macro.level:p.level},{"mode",p.config.mode()},{"swa",p.config.swa},{"F",p.config.radius},{"outcome-legend","-2 outside, -1 untested, 0 observed dead, 1 observed alive, 2 SWA inferred dead, 3 SWA inferred alive"},{"measurements",rows}});
    if(p.solverVersion>=9)j["path-distance-limit"]=p.pathDistance.value_or(defaultDistance);
    if(p.solverVersion>=31)j["endpoint-distance-policy"]=EndpointDistancePolicy;
    if(!pendingReferences.asArray().unwrap().empty())j["pending-references"]=pendingReferences;
    if(p.config.compareRelease)j["release-search-comparison"]=true;
    if(p.config.freshCbf)j["fresh-cbf-checkpoint"]=true;
    if(p.solverVersion>=14)j["interval-policy"]=p.solverVersion>=15?"neighbor-one-frame; late click carries next input by +1; second-next clearance 2; +/-F and recording bounds":"neighbor times +/- one 240 Hz frame; clipped to +/-F and recording bounds";
    if(p.solverVersion>=12)j["horizon-policy"]=p.config.accurate?"min(t_c3,t_c3+y); virtual tail unchanged":"min(t,t+input-offset); virtual tail unchanged";
    if(p.solverVersion>=13&&p.config.cbf)j["reference-policy"]=p.solverVersion>=17?"accepted baseline references retained in subsequent prefixes; future references excluded from an earlier input; carried successor reference may be fractional":p.solverVersion>=16?"origin-verified references retained in subsequent prefixes; future references excluded from an earlier input; carried successor reference may be fractional":p.solverVersion>=15?"local per-input reference-offset in 240 Hz frames; current trial only; prefix and other inputs use original macro times":"per-input reference-offset in 240 Hz frames; windows relative to that reference; prior completed corrections retained; original macro unchanged";
    if(p.solverVersion>=16&&p.config.cbf&&p.config.swa)j["verification-policy"]=p.solverVersion>=17?"checkpoint trials; rebuild one checkpoint from macro origin on large drift or failed +0; no mandatory boundary audit":"normal control and observed alive/dead edge brackets checked from macro origin; mismatch remeasures whole input from origin";
    if(p.solverVersion>=18&&p.config.cbf)j["cbf-timestamp-policy"]=cbfTimestampPolicyForSolver(p.solverVersion);
    if(p.solverVersion>=19&&p.config.cbf)j["cbf-clock-policy"]=CbfClockPolicy;
    if(p.solverVersion>=20)j["trial-integrity-policy"]=TrialIntegrityPolicy;
    if(p.solverVersion>=21)j["checkpoint-rotation-policy"]=CheckpointRotationPolicy;
    if(p.solverVersion>=22&&p.config.cbf)j["cbf-resume-policy"]=CbfResumePolicy;
    if(p.solverVersion>=23&&p.config.cbf)j["cbf-bisection-steps"]=p.solverVersion>=28?p.config.bisectionSteps:cbfBisectionStepsForSolver(p.solverVersion);
    if(p.solverVersion>=28&&p.config.cbf)j["cbf-boundary-guard"]=cbfBoundaryGuard(p.config.bisectionSteps);
    if(p.solverVersion>=26&&p.config.cbf)j["endpoint-reference-policy"]=EndpointReferencePolicy;
    if(p.solverVersion>=29)j["completion-policy"]=CompletionPolicy;
    if(p.config.accurate){auto pairs=matjson::Value::array();for(auto const& pair:p.pairs)pairs.push(encodePairResult(pair,macro));j["accurate-version"]=p.accurateVersion;j["pairs"]=pairs;}
    return j;
}
Profile decodeProfile(matjson::Value const& j,Macro const& macro,std::string const& expectedHash,std::string const& currentLevel){
        auto solver=field<int>(j,"solver-version");
        if(field<std::string>(j,"format")!="installb.fww"||field<int>(j,"version")!=1||solver<3||solver>SolverVersion)throw std::runtime_error("Results from the old survival solver must be remeasured");
        Profile p;p.solverVersion=solver;p.hash=field<std::string>(j,"macro-sha256");
        if(solver>=29&&field<std::string>(j,"completion-policy")!=CompletionPolicy)throw std::runtime_error("Unsupported trial completion policy");
        if(solver>=31&&field<std::string>(j,"endpoint-distance-policy")!=EndpointDistancePolicy)throw std::runtime_error("Unsupported trial endpoint distance policy");
        if(solver>=9){
            p.pathDistance=field<double>(j,"path-distance-limit");
            if(!std::isfinite(*p.pathDistance)||*p.pathDistance<=0)throw std::runtime_error("Invalid path distance limit");
        }
        if(p.hash!=expectedHash)throw std::runtime_error("Results do not belong to this macro (SHA-256 mismatch)");
        auto measured=j["measured-level-sha256"].as<std::string>();
        p.level=measured?measured.unwrap():macro.level;
        if(!profileRevisionMatches(macro.level,p.level,currentLevel))throw std::runtime_error("Results were measured on a different level revision; remeasure this revision");
        auto mode=field<std::string>(j,"mode");if(mode!="fast"&&mode!="cbf fast"&&mode!="accurate")throw std::runtime_error("Invalid result mode");
        p.config={field<int>(j,"F"),field<bool>(j,"swa"),mode=="cbf fast",mode=="accurate"};
        if(p.config.cbf){
            p.config.bisectionSteps=solver>=28?field<int>(j,"cbf-bisection-steps"):cbfBisectionStepsForSolver(solver);
            if(!validCbfBisectionSteps(p.config.bisectionSteps))throw std::runtime_error("Invalid CBF bisection precision");
            if(solver>=28&&field<double>(j,"cbf-boundary-guard")!=cbfBoundaryGuard(p.config.bisectionSteps))throw std::runtime_error("CBF boundary guard does not match its bisection precision");
        }
        if(j.contains("release-search-comparison"))p.config.compareRelease=field<bool>(j,"release-search-comparison");
        if(j.contains("fresh-cbf-checkpoint"))p.config.freshCbf=field<bool>(j,"fresh-cbf-checkpoint");
        if(p.config.freshCbf&&(solver<14||!p.config.cbf))throw std::runtime_error("Fresh CBF checkpoints require a CBF fast solver14 profile");
        if(p.config.compareRelease&&(solver<14||p.config.accurate))throw std::runtime_error("Release comparison is only supported for fast/CBF fast solver14 profiles");
        if(solver>=16&&p.config.cbf&&p.config.swa){
            auto expected=solver>=17?"checkpoint trials; rebuild one checkpoint from macro origin on large drift or failed +0; no mandatory boundary audit":"normal control and observed alive/dead edge brackets checked from macro origin; mismatch remeasures whole input from origin";
            if(field<std::string>(j,"verification-policy")!=expected)throw std::runtime_error("Unsupported CBF checkpoint recovery policy");
        }
        if(solver>=18&&p.config.cbf&&field<std::string>(j,"cbf-timestamp-policy")!=cbfTimestampPolicyForSolver(solver))throw std::runtime_error("Unsupported CBF timestamp policy");
        if(solver>=26&&p.config.cbf&&field<std::string>(j,"endpoint-reference-policy")!=EndpointReferencePolicy)throw std::runtime_error("Unsupported CBF endpoint reference policy");
        if(solver>=19&&p.config.cbf&&field<std::string>(j,"cbf-clock-policy")!=CbfClockPolicy)throw std::runtime_error("Unsupported CBF clock policy");
        if(solver>=20&&field<std::string>(j,"trial-integrity-policy")!=TrialIntegrityPolicy)throw std::runtime_error("Unsupported trial integrity policy");
        if(solver>=21&&field<std::string>(j,"checkpoint-rotation-policy")!=CheckpointRotationPolicy)throw std::runtime_error("Unsupported dash checkpoint rotation policy");
        if(solver>=22&&p.config.cbf&&field<std::string>(j,"cbf-resume-policy")!=CbfResumePolicy)throw std::runtime_error("Unsupported CBF resume priming policy");
        if(solver>=23&&solver<28&&p.config.cbf&&field<int>(j,"cbf-bisection-steps")!=cbfBisectionStepsForSolver(solver))throw std::runtime_error("Unsupported CBF bisection precision");
        bool continuousBounds=p.config.cbf&&(macro.cbf||solver>=30);
        auto bounds=intervals(macro,p.config.radius,continuousBounds,solver);
        std::vector<double> references(macro.inputs.size(),0);
        if(solver>=16&&p.config.cbf){
            auto collect=[&](matjson::Value const& row){auto i=field<std::size_t>(row,"index");if(i>=references.size())throw std::runtime_error("Invalid CBF reference input");if(row.contains("reference-offset")){double value=field<double>(row,"reference-offset");if(!std::isfinite(value))throw std::runtime_error("Invalid CBF reference offset");references[i]=value;}};
            for(auto const& row:field<std::vector<matjson::Value>>(j,"measurements"))collect(row);
            if(j.contains("pending-references"))for(auto const& row:field<std::vector<matjson::Value>>(j,"pending-references"))collect(row);
            for(std::size_t i=0;i<bounds.size();++i){
                auto domain=referenceDomain(macro,i,continuousBounds,solver,references);domain.effective=bounds[i].effective;
                bounds[i]=plannedReferenceBounds(domain,references[i],p.config.radius);
            }
        }
        auto validReference=[&](std::size_t i,double value){
            if(!std::isfinite(value))return false;
            if(value==std::round(value))return true;
            if(solver>=30){
                return i&&references[i-1]>0&&std::abs(inputTime(macro.inputs[i-1],true)+references[i-1]-inputTime(macro.inputs[i],true)-value)<1e-8;
            }
            // Ordinary reference searches are integer ticks. The only fractional
            // reference is an immediate successor carried by a verified click.
            return solver>=16&&i&&macro.inputs[i-1].down&&references[i-1]>0&&std::abs(value-(inputTime(macro.inputs[i-1],macro.cbf)+references[i-1]+1-inputTime(macro.inputs[i],macro.cbf)))<1e-8;
        };
        p.results.resize(macro.inputs.size());for(std::size_t i=0;i<p.results.size();++i)p.results[i].index=i;
        std::set<std::size_t> pending;
        if(j.contains("pending-references")){
            if(!p.config.cbf||solver<13)throw std::runtime_error("Pending references require a CBF reference-aware profile");
            for(auto const& reference:field<std::vector<matjson::Value>>(j,"pending-references")){
                auto i=field<std::size_t>(reference,"index");double offset=field<double>(reference,"reference-offset");
                if(i>=p.results.size()||!pending.insert(i).second||!validReference(i,offset))throw std::runtime_error("Invalid pending CBF reference");
                bounds[i]=referenceBounds(referenceDomain(macro,i,continuousBounds,solver,references),offset,p.config.radius);
                p.results[i].referenceOffset=offset;
            }
        }
        auto rows=j["measurements"].asArray();if(!rows)throw std::runtime_error("Missing measurements");
        std::set<std::size_t> seen;
        for(auto const& r:rows.unwrap()) {
            auto i=field<std::size_t>(r,"index");if(i>=macro.inputs.size()||!seen.insert(i).second)throw std::runtime_error("Invalid or duplicate input index");
            if(pending.contains(i))throw std::runtime_error("A pending CBF reference cannot also be a completed result");
            auto const& e=macro.inputs[i];
            if(macro.version>=4&&field<double>(r,"frame-fraction")!=e.fraction)throw std::runtime_error("Result subframe time mismatch");
            if(field<Frame>(r,"frame")!=e.frame||field<bool>(r,"down")!=e.down||field<int>(r,"button")!=e.button||field<bool>(r,"player2")!=e.player2)throw std::runtime_error("Result event mismatch");
            Measurement m;m.index=i;m.complete=true;m.ignored=field<bool>(r,"ignored");
            if(r.contains("release-comparison")&&(!p.config.compareRelease||!e.down))throw std::runtime_error("Release comparison attached to an unsupported input/profile");
            if(r.contains("reference-offset")){
                m.referenceOffset=field<double>(r,"reference-offset");
                if(solver<13||!p.config.cbf||!validReference(i,m.referenceOffset))throw std::runtime_error("Invalid CBF reference offset");
                bounds[i]=referenceBounds(referenceDomain(macro,i,continuousBounds,solver,references),m.referenceOffset,p.config.radius);
            }
            m.x=field<float>(r,"x");m.y=field<float>(r,"y");m.hasPosition=true;
            if(!std::isfinite(m.x)||!std::isfinite(m.y))throw std::runtime_error("Invalid marker position");
            m.outcomes=field<std::vector<int>>(r,"outcomes");m.display=field<std::string>(r,"display-override");
            if(r.contains("text-override"))m.customLabel=field<std::string>(r,"text-override");
            if(p.config.accurate){
                int width=field<int>(r,"accurate-width");
                if(m.ignored||!validDisplay(m.display)||width<0||width>2*p.config.radius+1||!m.outcomes.empty()||!field<std::vector<matjson::Value>>(r,"windows").empty())throw std::runtime_error("Invalid accurate summary");
                m.accurateWidth=width;p.results[i]=std::move(m);continue;
            }
            if(!validDisplay(m.display)||(!p.config.swa&&m.ignored))throw std::runtime_error("Invalid display override or ignore flag");
            if(m.outcomes.size()!=std::size_t(2*p.config.radius+1))throw std::runtime_error("Invalid outcome vector length");
            if(m.outcomes[p.config.radius]!=Alive)throw std::runtime_error("Completed result lacks a surviving +0 baseline");
            for(int f=-p.config.radius;f<=p.config.radius;++f){
                auto o=m.outcomes[f+p.config.radius];if(o<Outside||o>InferredAlive)throw std::runtime_error("Invalid outcome code");
                bool outside=f<bounds[i].lo||f>bounds[i].hi;
                if(outside&&o!=Outside)throw std::runtime_error("Outcome outside legal bounds");
                if(!outside&&(o==Outside||(!m.ignored&&o==Unknown)))throw std::runtime_error("Incomplete outcome data in a completed result");
                if(!p.config.swa&&(o==InferredDead||o==InferredAlive))throw std::runtime_error("Non-SWA result contains inferred outcomes");
            }
            auto windows=r["windows"].asArray();if(!windows)throw std::runtime_error("Missing windows");
            double previous=-1e9;
            for(auto const& w:windows.unwrap()) {
                Window v{field<double>(w,"left"),field<double>(w,"right"),field<double>(w,"width"),field<bool>(w,"open-left"),field<bool>(w,"open-right"),field<bool>(w,"original")};
                if(!std::isfinite(v.left)||!std::isfinite(v.right)||!std::isfinite(v.width)||v.left>v.right||v.width<0||v.left<bounds[i].left-1e-6||v.right>bounds[i].right+1e-6||v.left<previous)throw std::runtime_error("Invalid window geometry");
                auto expected=v.right-v.left+(p.config.cbf?0.:1.);
                if(std::abs(v.width-expected)>1e-6||v.original!=(v.left<=0&&v.right>=0))throw std::runtime_error("Window width/original marker mismatch");
                if((v.openLeft&&std::abs(v.left+p.config.radius)>1e-6)||(v.openRight&&std::abs(v.right-p.config.radius)>1e-6))throw std::runtime_error("Open flag outside full F endpoint");
                previous=v.right;m.windows.push_back(v);
            }
            if(r.contains("release-comparison"))m.releaseComparison=decodeComparison(r["release-comparison"],bounds[i],p.config);
            p.results[i]=std::move(m);
        }
        if(p.config.accurate){
            p.accurateVersion=field<int>(j,"accurate-version");
            if(p.accurateVersion<2||p.accurateVersion>4)throw std::runtime_error("Unsupported accurate algorithm; remeasure accurate results");
            std::set<std::size_t> pairSeen;
            for(auto const& row:field<std::vector<matjson::Value>>(j,"pairs")){
                auto pair=decodePair(row,macro,p.config.radius,bounds,p.accurateVersion);
                if(p.accurateVersion>=3&&!pair.baselineVerified)throw std::runtime_error("Accurate pair lacks repeatable baseline verification");
                if(!pairSeen.insert(pair.pair.first).second)throw std::runtime_error("Duplicate accurate pair");
                if(!p.results[pair.pair.first].complete||(pair.pair.second&&!p.results[*pair.pair.second].complete))throw std::runtime_error("Pair references an unfinished accurate summary");
                p.pairs.push_back(std::move(pair));
            }
            auto verified=p.results;for(auto& r:verified)if(r.complete)r.accurateWidth=2*p.config.radius+1;
            for(auto const& pair:p.pairs)applyPairWidths(verified,pair,p.config.radius);
            for(std::size_t i=0;i<verified.size();++i)if(verified[i].accurateWidth!=p.results[i].accurateWidth)throw std::runtime_error("Accurate summary is inconsistent with pair minima");
            // Keep historical results loadable, without promoting them into
            // the current algorithm's resume cache.
            p.config.swa=true;
        }
    return p;
}
std::string profileResumeIssue(Profile const& profile,std::string const& hash,Config const& config,std::string const& level,double distance){
    if(profile.hash!=hash)return "the macro content changed";
    if(profile.level!=level)return "the level revision changed";
    if(profile.config!=config)return "the measurement mode, SWA, F, comparison, fresh-checkpoint or bisection setting changed";
    if(profile.solverVersion!=SolverVersion)return "the saved solver version differs from the current solver";
    if(config.accurate&&profile.accurateVersion!=4)return "the saved accurate algorithm is historical";
    if(!profile.pathDistance)return "the saved distance metadata is missing";
    if(*profile.pathDistance!=distance)return "saved distance "+std::to_string(*profile.pathDistance)+" differs from current distance "+std::to_string(distance);
    return {};
}
}
