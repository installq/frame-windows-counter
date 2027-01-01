#include "MacroJSON.hpp"
#include <stdexcept>
#include <cmath>
#include <map>
namespace fwc {
matjson::Value encodePackedShifts(std::vector<FollowingShift> const& shifts){
    auto rows=matjson::Value::array();
    for(auto const& shift:shifts)rows.push(matjson::makeObject({{"input",shift.input},{"before",shift.before},{"after",shift.after}}));
    return rows;
}
namespace {
template<class T> T field(matjson::Value const& j,char const* key){
    auto r=j[key].as<T>();if(!r)throw std::runtime_error(std::string("Invalid or missing macro field: ")+key);return r.unwrap();
}
matjson::Value encodeOptimization(OptimizationProgress const& p){
    auto steps=matjson::Value::array();
    for(auto const& s:p.steps){
        auto r=matjson::Value::array();for(int count:s.r)r.push(count);
        auto row=matjson::makeObject({{"input",s.input},{"before",s.before},{"after",s.after},{"partner",s.partner?matjson::Value(*s.partner):matjson::Value(nullptr)},{"third",s.third?matjson::Value(*s.third):matjson::Value(nullptr)},{"R",r},{"left",s.left},{"right",s.right},{"offset",s.offset}});
        if(p.version>=3)row["skipped"]=s.skipped;
        if(p.version>=7)row["packed-shifts"]=encodePackedShifts(s.packed);
        else if(p.version==6)row["following-shift"]=s.following?matjson::makeObject({{"input",s.following->input},{"before",s.following->before},{"after",s.following->after}}):matjson::Value(nullptr);
        steps.push(row);
    }
    auto json=matjson::makeObject({{"version",p.version},{"F",p.radius},{"level",p.level},{"source-hash",p.sourceHash},{"working-hash",p.workingHash},{"next-input",p.next},{"finished",p.finished},{"steps",steps}});
    if(p.version>=2)json["path-distance-limit"]=p.pathDistance;
    if(p.version>=3){json["policy"]=OptimizationPolicy;json["validation"]="pair-horizon-only";}
    if(p.version>=4)json["interval-policy"]=p.version>=7?"pack-in-macro-order":p.version==6?"late-click-carries-next":"neighbor-one-frame";
    if(p.version>=8)json["endpoint-distance-policy"]=EndpointDistancePolicy;
    if(p.version>=5){
        auto rebases=matjson::Value::array();
        for(auto const& r:p.rebases){
            auto row=matjson::makeObject({{"input",r.input},{"frontier",r.frontier},{"before",r.before},{"after",r.after},{"release",r.release?matjson::makeObject({{"index",*r.release},{"before",r.releaseBefore},{"after",r.releaseAfter}}):matjson::Value(nullptr)}});
            if(p.version>=7)row["packed-shifts"]=encodePackedShifts(r.packed);
            else if(p.version==6)row["following-shift"]=r.following?matjson::makeObject({{"input",r.following->input},{"before",r.following->before},{"after",r.following->after}}):matjson::Value(nullptr);
            rebases.push(row);
        }
        json["reference-rebases"]=rebases;json["baseline-policy"]="fast-first-alive/0,-1,+1/2F";
    }
    return json;
}
OptimizationProgress decodeOptimization(matjson::Value const& j,Macro const& m){
    OptimizationProgress p;p.version=field<int>(j,"version");p.radius=field<int>(j,"F");p.level=field<std::string>(j,"level");p.sourceHash=field<std::string>(j,"source-hash");p.workingHash=field<std::string>(j,"working-hash");p.next=field<std::size_t>(j,"next-input");p.finished=field<bool>(j,"finished");
    if(p.version>=2)p.pathDistance=field<double>(j,"path-distance-limit");
    else p.pathDistance=30; // v1's implicit historical limit, not today's default
    if((p.version<1||p.version>OptimizationVersion)||!std::isfinite(p.pathDistance)||p.pathDistance<=0||p.radius<1||p.radius>120||p.next>m.inputs.size()||p.finished!=(p.next==m.inputs.size())||p.sourceHash.empty()||p.workingHash.empty())throw std::runtime_error("Invalid optimize progress header");
    if(p.version>=3&&(field<std::string>(j,"policy")!=OptimizationPolicy||field<std::string>(j,"validation")!="pair-horizon-only"))throw std::runtime_error("Unsupported optimize policy");
    if(p.version>=4&&field<std::string>(j,"interval-policy")!=(p.version>=7?"pack-in-macro-order":p.version==6?"late-click-carries-next":"neighbor-one-frame"))throw std::runtime_error("Unsupported optimize interval policy");
    if(p.version>=8&&field<std::string>(j,"endpoint-distance-policy")!=EndpointDistancePolicy)throw std::runtime_error("Unsupported optimize endpoint distance policy");
    auto following=[&](matjson::Value const& row,std::size_t input,Frame before,Frame after)->std::optional<FollowingShift>{
        if(p.version!=6)return {};
        auto const& value=row["following-shift"];if(value.isNull())return {};
        FollowingShift f{field<std::size_t>(value,"input"),field<Frame>(value,"before"),field<Frame>(value,"after")};
        if(input>=m.inputs.size()||!m.inputs[input].down||after<=before||f.input!=input+1||f.input>=m.inputs.size()||f.before<before||f.before>=f.after||f.after!=after+1)throw std::runtime_error("Invalid optimize following shift");
        return f;
    };
    auto packed=[&](matjson::Value const& row,std::size_t target,Frame after,std::optional<std::size_t> release={},Frame releaseAfter=0){
        std::vector<FollowingShift> shifts;
        if(p.version<7)return shifts;
        for(auto const& value:field<std::vector<matjson::Value>>(row,"packed-shifts")){
            FollowingShift shift{field<std::size_t>(value,"input"),field<Frame>(value,"before"),field<Frame>(value,"after")};
            if(shift.input>=m.inputs.size()||shift.input==target||shift.input==release||shift.before==shift.after||
                (shift.after!=after&&(!release||shift.after!=releaseAfter))||(!shifts.empty()&&shifts.back().input>=shift.input))throw std::runtime_error("Invalid optimize packed shift");
            shifts.push_back(shift);
        }
        return shifts;
    };
    auto rows=j["steps"].asArray();if(!rows||rows.unwrap().size()!=p.next)throw std::runtime_error("Invalid optimize committed step count");
    for(auto const& row:rows.unwrap()){
        OptimizationStep s;s.input=field<std::size_t>(row,"input");s.before=field<Frame>(row,"before");s.after=field<Frame>(row,"after");s.offset=field<int>(row,"offset");s.left=field<int>(row,"left");s.right=field<int>(row,"right");
        if(!row["partner"].isNull())s.partner=field<std::size_t>(row,"partner");if(!row["third"].isNull())s.third=field<std::size_t>(row,"third");
        auto counts=row["R"].asArray();if(!counts)throw std::runtime_error("Missing optimize R array");
        for(auto const& value:counts.unwrap()){auto count=value.as<int>();if(!count)throw std::runtime_error("Invalid optimize R count");s.r.push_back(count.unwrap());}
        if(p.version>=3)s.skipped=field<bool>(row,"skipped");
        s.following=following(row,s.input,s.before,s.after);
        s.packed=packed(row,s.input,s.after);
        if(s.input!=p.steps.size()||(p.version<7&&s.after!=m.inputs[s.input].frame)||s.before<m.first||s.before>1'000'000'000||s.after-s.before!=s.offset)throw std::runtime_error("Optimize committed input/progress mismatch");
        if(s.skipped){
            if(s.before!=s.after||s.offset||s.left||s.right||s.partner||s.third||!s.r.empty()||s.following||!s.packed.empty())throw std::runtime_error("Invalid skipped optimize entry");
        }else{
            auto best=accurateCalc(s.r,p.radius);
            if(s.left!=best.left||s.right!=best.right||s.offset!=optimizationCenter(s.r,p.radius))throw std::runtime_error("Optimize committed midpoint/progress mismatch");
        }
        if((s.partner&&(*s.partner<=s.input||*s.partner>=m.inputs.size()))||(s.third&&(!s.partner||*s.third<=*s.partner||*s.third>=m.inputs.size())))throw std::runtime_error("Invalid optimize partner order");
        p.steps.push_back(std::move(s));
    }
    if(p.version>=5){
        if(field<std::string>(j,"baseline-policy")!="fast-first-alive/0,-1,+1/2F")throw std::runtime_error("Unsupported optimize baseline policy");
        auto rebases=j["reference-rebases"].asArray();if(!rebases)throw std::runtime_error("Missing optimize reference rebases");
        std::size_t lastFrontier=0;
        for(auto const& row:rebases.unwrap()){
            OptimizationRebase r;r.input=field<std::size_t>(row,"input");r.frontier=field<std::size_t>(row,"frontier");r.before=field<Frame>(row,"before");r.after=field<Frame>(row,"after");
            if(r.frontier>p.next||r.frontier<lastFrontier||r.input<r.frontier||r.input>=m.inputs.size()||std::abs(r.after-r.before)>2*p.radius)throw std::runtime_error("Invalid optimize reference input/frontier");
            lastFrontier=r.frontier;r.following=following(row,r.input,r.before,r.after);
            if(!row["release"].isNull()){
                r.release=field<std::size_t>(row["release"],"index");r.releaseBefore=field<Frame>(row["release"],"before");r.releaseAfter=field<Frame>(row["release"],"after");
                if(!m.inputs[r.input].down||nextKind(m,r.input,false)!=r.release||r.releaseAfter-r.releaseBefore!=r.after-r.before)throw std::runtime_error("Invalid linked optimize reference release");
                if(r.following&&r.following->input==*r.release)throw std::runtime_error("Duplicate linked/following optimize shift");
            }
            r.packed=packed(row,r.input,r.after,r.release,r.releaseAfter);
            p.rebases.push_back(r);
        }
        // Replay mutation history in frontier order. A carried successor may
        // subsequently be rebased or processed; verify every intermediate time.
        std::map<std::size_t,Frame> changed;
        auto track=[&](std::size_t input,Frame before,Frame after){
            if(input>=m.inputs.size()||before<m.first||before>=m.last||after<m.first||after>=m.last)throw std::runtime_error("Invalid optimize history timing");
            if(auto previous=changed.find(input);previous!=changed.end()&&previous->second!=before)throw std::runtime_error("Broken optimize reference/following history");
            changed[input]=after;
        };
        std::size_t rebase=0;
        for(std::size_t frontier=0;frontier<=p.next;++frontier){
            while(rebase<p.rebases.size()&&p.rebases[rebase].frontier==frontier){
                auto const& r=p.rebases[rebase++];track(r.input,r.before,r.after);
                if(r.release)track(*r.release,r.releaseBefore,r.releaseAfter);
                if(r.following)track(r.following->input,r.following->before,r.following->after);
                for(auto const& shift:r.packed)track(shift.input,shift.before,shift.after);
            }
            if(frontier<p.next){
                auto const& s=p.steps[frontier];track(s.input,s.before,s.after);
                if(s.following)track(s.following->input,s.following->before,s.following->after);
                for(auto const& shift:s.packed)track(shift.input,shift.before,shift.after);
            }
        }
        for(auto const& [input,after]:changed)if(after!=m.inputs[input].frame)throw std::runtime_error("Optimize reference/following history differs from the macro");
    }
    return p;
}
}
matjson::Value encodeMacro(Macro const& m){
    auto boundary=[](RecordingBoundary const& b){
        return matjson::makeObject({{"frame",b.frame},{"time",b.time},{"x",b.x},{"y",b.y},{"vy",b.velocityY}});
    };
    auto events=matjson::Value::array();
    for(auto const& e:m.inputs){
        auto row=matjson::makeObject({{"frame",e.frame},{"down",e.down},{"player2",e.player2},{"native-player1",e.nativePlayer1},{"button",e.button},{"x",e.x},{"y",e.y}});
        if(m.version>=3){
            row["phase"]=phaseName(e.phase);
            row["reference"]=e.reference?matjson::makeObject({{"level-time",e.reference->levelTime},{"velocity-y",e.reference->velocityY}}):matjson::Value(nullptr);
        }
        if(m.version>=4)row["frame-fraction"]=e.fraction;
        events.push(row);
    }
    auto holding=matjson::Value::array();for(auto const& p:m.initial)for(bool held:p)holding.push(held);
    auto j=matjson::makeObject({{"format","installb.fwmacro"},{"version",m.version},{"tps",240},{"name",m.name},{"level-sha256",m.level},{"first-frame",m.first},{"last-frame-exclusive",m.last},{"completed",m.finished},{"initial-holding",holding},{"events",events}});
    if(m.version>=4)j["cbf-recorded"]=m.cbf;
    if(m.version>=3){
        auto states=matjson::Value::array();
        if(m.initialButtons)for(auto const& s:*m.initialButtons)states.push(matjson::makeObject({{"jump-buffered",s.jumpBuffered},{"ring-jump",s.ringJump},{"was-jump-buffered",s.wasJumpBuffered},{"was-robot-jump",s.wasRobotJump},{"ring-jump-2",s.ringJump2},{"holding-left",s.holdingLeft},{"holding-right",s.holdingRight},{"left-pressed-first",s.leftPressedFirst},{"state-jump-buffered",int(s.stateJumpBuffered)}}));
        j["initial-buttons"]=states;
    }
    if(m.optimization)j["optimization"]=encodeOptimization(*m.optimization);
    if(m.origin){
        auto const& o=*m.origin;
        j["record-origin"]=matjson::makeObject({{"kind",int(o.kind)},{"state",boundary(o.state)},
            {"start-x",o.startX},{"start-y",o.startY},{"seed",o.seed},{"extra-delta",o.extraDelta}});
    }
    if(m.origin&&m.origin->levelSeeds){
        auto const& seeds=*m.origin->levelSeeds;
        j["level-seeds"]=matjson::makeObject({{"random",seeds.random},{"record",seeds.record},{"replay",seeds.replay}});
    }
    if(!m.draws.empty()){
        auto events=matjson::Value::array();
        for(auto const& [object,draws]:m.draws)for(auto const& draw:draws)
            events.push(matjson::makeObject({{"object",object},{"frame",draw.frame},{"seed",draw.seed}}));
        j["trigger-draws"]=std::move(events);
    }
    if(m.recordEnd)j["record-end"]=boundary(*m.recordEnd);
    if(!m.checkpoints.empty()){
        auto points=matjson::Value::array();
        for(auto const& point:m.checkpoints)points.push(boundary(point));
        j["record-checkpoints"]=std::move(points);
    }
    return j;
}
Macro decodeMacro(matjson::Value const& j){
    int version=field<int>(j,"version");
    if(field<std::string>(j,"format")!="installb.fwmacro"||version<1||version>4||field<int>(j,"tps")!=240)throw std::runtime_error("Only native FWC v1-v4 / 240 Hz macros are supported");
    Macro m;m.version=version==1?2:version;
    if(version>=4)m.cbf=field<bool>(j,"cbf-recorded");
    m.name=field<std::string>(j,"name");m.level=field<std::string>(j,"level-sha256");
    m.first=field<Frame>(j,"first-frame");m.last=field<Frame>(j,"last-frame-exclusive");m.finished=field<bool>(j,"completed");
    auto held=j["initial-holding"].asArray();if(!held||held.unwrap().size()!=6)throw std::runtime_error("initial-holding must contain six booleans");
    for(int p=0;p<2;++p)for(int b=0;b<3;++b){auto bit=held.unwrap()[p*3+b].as<bool>();if(!bit)throw std::runtime_error("initial-holding must contain booleans");m.initial[p][b]=bit.unwrap();}
    auto events=j["events"].asArray();if(!events)throw std::runtime_error("Missing events array");
    for(auto const& row:events.unwrap()){
        Input e{field<Frame>(row,"frame"),field<bool>(row,"down"),field<bool>(row,"player2"),field<int>(row,"button"),field<float>(row,"x"),field<float>(row,"y")};
        e.nativePlayer1=version>=2?field<bool>(row,"native-player1"):!e.player2;
        if(version>=4)e.fraction=field<double>(row,"frame-fraction");
        if(version>=3){
            auto phase=field<std::string>(row,"phase");bool found=false;
            for(auto value:{InputPhase::TickStart,InputPhase::CommandStart,InputPhase::Queue,InputPhase::QueueEnd,InputPhase::CommandEnd})if(phase==phaseName(value)){e.phase=value;found=true;break;}
            if(!found)throw std::runtime_error("Unknown native input phase");
            if(!row["reference"].isNull())e.reference=InputReference{field<double>(row["reference"],"level-time"),field<double>(row["reference"],"velocity-y")};
        }
        m.inputs.push_back(e);
    }
    if(version>=3){
        auto states=j["initial-buttons"].asArray();if(!states||(states.unwrap().size()!=0&&states.unwrap().size()!=2))throw std::runtime_error("initial-buttons must contain zero or two player states");
        if(!states.unwrap().empty()){
            m.initialButtons.emplace();int p=0;
            for(auto const& row:states.unwrap()){
                auto& s=(*m.initialButtons)[p++];
                s.jumpBuffered=field<bool>(row,"jump-buffered");s.ringJump=field<bool>(row,"ring-jump");s.wasJumpBuffered=field<bool>(row,"was-jump-buffered");s.wasRobotJump=field<bool>(row,"was-robot-jump");s.ringJump2=field<bool>(row,"ring-jump-2");
                s.holdingLeft=field<bool>(row,"holding-left");s.holdingRight=field<bool>(row,"holding-right");s.leftPressedFirst=field<bool>(row,"left-pressed-first");
                int state=field<int>(row,"state-jump-buffered");if(state<0||state>255)throw std::runtime_error("Invalid buffered input state");s.stateJumpBuffered=state;
            }
        }
    }
    auto boundary=[](matjson::Value const& row){
        return RecordingBoundary{field<Frame>(row,"frame"),field<double>(row,"time"),field<float>(row,"x"),field<float>(row,"y"),field<double>(row,"vy")};
    };
    if(j.contains("record-origin")){
        auto const& row=j["record-origin"];
        int kind=field<int>(row,"kind");
        if(kind<0||kind>2)throw std::runtime_error("Unknown recording origin");
        m.origin=RecordingOrigin{static_cast<RecordingOrigin::Kind>(kind),boundary(row["state"]),
            field<float>(row,"start-x"),field<float>(row,"start-y"),field<std::uint64_t>(row,"seed"),field<double>(row,"extra-delta")};
    }
    if(j.contains("level-seeds")){
        if(!m.origin)throw std::runtime_error("Missing random state origin");
        auto const& seeds=j["level-seeds"];
        m.origin->levelSeeds=LevelSeeds{field<std::uint64_t>(seeds,"random"),field<std::uint64_t>(seeds,"record"),field<std::uint64_t>(seeds,"replay")};
    }
    if(j.contains("trigger-draws")){
        for(auto const& event:field<std::vector<matjson::Value>>(j,"trigger-draws")){
            int index=field<int>(event,"object");
            auto& draws=m.draws[index];
            auto time=field<Frame>(event,"frame");
            if(index<0||time< -1||(!draws.empty()&&time<draws.back().frame))throw std::runtime_error("Invalid random trigger sequence");
            draws.push_back({time,field<std::uint64_t>(event,"seed")});
        }
    }
    if(j.contains("record-end"))m.recordEnd=boundary(j["record-end"]);
    if(j.contains("record-checkpoints")){
        auto points=j["record-checkpoints"].asArray();
        if(!points||points.unwrap().size()>50)throw std::runtime_error("Invalid checkpoint list");
        for(auto const& point:points.unwrap())m.checkpoints.push_back(boundary(point));
    }
    if(auto error=validate(m);!error.empty())throw std::runtime_error(error);
    if(j.contains("optimization"))m.optimization=decodeOptimization(j["optimization"],m);
    if(version==1)upgradeLegacyRecording(m);
    return m;
}
matjson::Value canonicalMacro(Macro const& m){auto json=encodeMacro(m);json.erase("name");json.erase("optimization");json.erase("record-end");json.erase("record-checkpoints");return json;}
}
