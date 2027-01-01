#include "Core.hpp"
#include "Alignment.hpp"
#include "PhysicsBypass.hpp"
#include "MacroPolicy.hpp"
#include "InputModeGuard.hpp"
#include "SceneSession.hpp"
#include "CheckpointOrder.hpp"
#include "PairJSON.hpp"
#include "MacroJSON.hpp"
#include "MacroImport.hpp"
#include "ProfileJSON.hpp"
#include "WindowOverlay.hpp"
#include "ReferencePath.hpp"
#include "CbfTiming.hpp"
#include "TrialIntegrity.hpp"
#include "CbfCheckpointGate.hpp"
#include "CbfGameplayContext.hpp"
#include "ReplayFeedback.hpp"
#include "TrialOpaque.hpp"
#include "TrialItems.hpp"
#include "TrialLayer.hpp"
#include "RecoveryBudget.hpp"
#include "CheckpointInput.hpp"
#include "TrialMotion.hpp"
#include "TrialPose.hpp"
#include "DashRotation.hpp"
#include "AsyncSave.hpp"
#include "CompletionGate.hpp"
#include <future>
#include <deque>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <set>
using namespace fwc;
void check(bool ok,char const* description){if(!ok)throw std::runtime_error(description);}
Input event(Frame f,bool down){return {f,down,false,1,0,0};}
void dashRotationCheckpoint(){
    struct Interval {
        float duration=1,elapsed=0,speed=1;bool first=true;int tag=-1;
        float& m_elapsed=elapsed;bool& m_bFirstTick=first;
        float getDuration(){return duration;}void setDuration(float v){duration=v;}
        float getSpeedMod(){return speed;}void setSpeedMod(float v){speed=v;}
        int getTag(){return tag;}void setTag(int v){tag=v;}
        void start(){elapsed=0;first=true;}
    };
    struct Rotate:Interval {
        float m_fAngleX=-720,m_fAngleY=-720,m_fStartAngleX=17,m_fStartAngleY=19;
        void startAt(float x,float y){start();m_fStartAngleX=x;m_fStartAngleY=y;}
        float step(float dt){if(first){first=false;elapsed=0;}else elapsed+=dt*speed;return m_fStartAngleX+m_fAngleX*std::min(1.f,elapsed/duration);}
    };
    Interval originalRepeat;originalRepeat.tag=12;originalRepeat.speed=.75f;
    Rotate original;original.duration=.5f;original.elapsed=.271f;original.first=false;original.speed=1.25f;original.tag=7;
    original.m_fStartAngleY=29;
    DashRotation checkpoint;checkpoint.capture(&originalRepeat,&original);
    check(checkpoint.valid(),"mid-dash repeat/rotation snapshot retains a valid native action phase");
    auto copied=checkpoint;
    // Native reset recreates the spin and changes the child pose. Merely
    // running a copied action starts at elapsed0 with that new sprite angle.
    for(int trial=0;trial<5;++trial){
        Interval restoredRepeat;Rotate restored;
        restoredRepeat.start();restored.startAt(90+trial*80,200);
        checkpoint.restore(&restoredRepeat,&restored);
        check(restored.elapsed==original.elapsed&&restored.first==original.first&&restored.duration==original.duration&&restored.speed==original.speed&&restored.tag==7&&restoredRepeat.tag==12&&restoredRepeat.speed==.75f,"restore AFTER native start restores elapsed, first-tick, duration, speed and both action tags");
        check(restored.m_fStartAngleX==17&&restored.m_fStartAngleY==29&&restored.m_fAngleX==-720&&restored.m_fAngleY==-720,"dash restoration preserves child rotation starting angles, not only the player root angle");
        Rotate reference;reference.duration=original.duration;reference.elapsed=original.elapsed;reference.first=original.first;reference.speed=original.speed;
        reference.m_fStartAngleX=original.m_fStartAngleX;
        for(int tick=0;tick<30;++tick)check(restored.step(1.f/240)==reference.step(1.f/240),"repeated restoration continues the same mid-dash rotation rather than restarting the spin");
        check(copied.rotation.elapsed==checkpoint.rotation.elapsed&&copied.startX==checkpoint.startX,"mutating a trial action cannot mutate a copied checkpoint");
    }
    // A CBF priming callback must not consume an action first tick or phase.
    Interval repeat;Rotate rotate;checkpoint.restore(&repeat,&rotate);
    auto before=rotate.elapsed;rotate.step(1.f/240);check(rotate.elapsed!=before,"control model advances a running rotation if priming is left unguarded");
    checkpoint.restore(&repeat,&rotate);check(rotate.elapsed==before&&!rotate.first,"priming rollback restores phase without using action update/step to seek");
    original.first=true;original.elapsed=0;checkpoint.capture(&originalRepeat,&original);
    rotate.startAt(123,456);checkpoint.restore(&repeat,&rotate);
    check(rotate.first&&rotate.step(1.f/240)==original.m_fStartAngleX,"a newly created dash rotation retains its first-tick behavior");
}
int auditRecordedCbfTrace(char const* filename){
    std::ifstream file(filename);if(!file)throw std::runtime_error("Cannot read captured CBF trace");
    PrefixAudit audit;std::vector<ScheduledInput> executed;
    std::deque<matjson::Value> queued;std::uintptr_t checkpoint=0;bool active=false;
    std::size_t callbacks=0,observations=0,clockFailures=0,prefixFailures=0;
    auto examples=matjson::Value::array();
    auto players=[](matjson::Value const& json){
        IntegrityPlayers state{};auto& p=state[0];p.active=true;
        auto number=[&](char const* key){return json[key].as<double>().unwrap();};
        p.x=number("x");p.y=number("y");p.vy=number("vy");p.rotationX=number("rotation-x");p.rotationY=number("rotation-y");
        char const* flags[]{"ground","slope","dash","held","jump-buffered","upside-down","ship","wave","robot"};
        for(std::size_t i=0;i<std::size(flags);++i)if(json[flags[i]].as<bool>().unwrap())p.flags|=1u<<i;
        return state;
    };
    auto observe=[&](matjson::Value const& row,PrefixStage stage,double time,std::vector<ScheduledInput> schedule,matjson::Value const& player){
        if(!active)return;
        ++observations;PrefixScope scope{"captured-macro",checkpoint,row["index"].as<std::size_t>().unwrap()};
        if(auto difference=audit.observe(scope,schedule,stage,time,players(player))){
            ++prefixFailures;if(examples.asArray().unwrap().size()<5)examples.push(matjson::makeObject({{"input",scope.input+1},{"time",time},{"stage",int(stage)},{"field",difference->field},{"expected-x",difference->expected.x},{"actual-x",difference->actual.x},{"expected-angle",difference->expected.rotationX},{"actual-angle",difference->actual.rotationX}}));
        }
    };
    for(std::string line;std::getline(file,line);){
        if(line.empty())continue;auto parsed=matjson::parse(line);if(!parsed)throw std::runtime_error("Trace must contain compact complete JSONL records");
        auto row=parsed.unwrap();auto event=row["event"].as<std::string>().unwrap();
        if(event=="checkpoint-created"){++checkpoint;audit.reset();active=false;queued.clear();executed.clear();}
        if(event=="checkpoint-restored"){active=false;queued.clear();executed.clear();}
        if(event=="trial-start"){active=true;queued.clear();executed.clear();}
        if(event=="trial")active=false;
        if(event=="input-queued")queued.push_back(row);
        if(event=="player-before-cbf-update"&&!row["native-mid-step"].as<bool>().unwrap())observe(row,PrefixStage::BeforeCbfUpdate,row["tick-frame"].as<double>().unwrap(),executed,row["player"]);
        if(event!="input-callback")continue;
        ++callbacks;
        bool valid=!queued.empty();
        if(valid){
            auto expected=queued.front();queued.pop_front();
            for(auto key:{"event-index","scheduled-time","endpoint-marker","down"})valid=valid&&expected[key]==row[key];
            valid=valid&&cbfQueuedClockMatches(row["tick-frame"].as<Frame>().unwrap(),expected["clock-begin"].as<double>().unwrap(),expected["clock-end"].as<double>().unwrap(),expected["queued-timestamp"].as<double>().unwrap(),row["captured-frame"].as<Frame>().unwrap(),row["captured-begin"].as<double>().unwrap(),row["native-current-frame"].as<double>().unwrap(),row["native-steps"].as<int>().unwrap(),row["native-mid-step"].as<bool>().unwrap(),row["native-input-timestamp"].as<double>().unwrap(),{row["native-event-frame"].as<Frame>().unwrap(),row["native-event-fraction"].as<double>().unwrap(),row["native-boundary"].as<bool>().unwrap()});
        }
        if(!valid){++clockFailures;if(examples.asArray().unwrap().size()<5)examples.push(matjson::makeObject({{"event","clock-failure"},{"input",row["index"]},{"time",row["scheduled-time"]}}));}
        if(row["endpoint-marker"].as<bool>().unwrap())continue;
        ScheduledInput current{row["scheduled-time"].as<double>().unwrap(),row["event-index"].as<std::size_t>().unwrap()};
        auto history=executed;history.push_back(current);
        if(current.index==row["index"].as<std::size_t>().unwrap())observe(row,PrefixStage::BeforeInput,current.time,history,row["state-before-input"]);
        executed.push_back(current);
    }
    auto result=matjson::makeObject({{"file",filename},{"callbacks",callbacks},{"state-observations",observations},{"clock-failures",clockFailures},{"same-prefix-failures",prefixFailures},{"examples",examples},{"limit","Read-only captured P1 witnesses; no live physics or unlogged snapshot fields simulated"}});
    std::cout<<result.dump()<<'\n';return clockFailures||prefixFailures?1:0;
}
void trialIntegrityRegression(){
    // Actual Trip A click #174: both attempts used the same click time.
    // Only a release 27.74 frames after the source click changed in the future.
    Macro trip;trip.cbf=true;trip.version=4;trip.last=12600;
    trip.inputs={event(12370,true),event(12398,false),event(12512,true)};
    trip.inputs[0].fraction=.661074696689;trip.inputs[1].fraction=.4058464878;trip.inputs[2].fraction=.8575371427;
    double time=inputTime(trip.inputs[0],true)+4.0625;
    auto fixed=trialSchedule(trip,12350,0,4.0625,false,true);
    auto shifted=trialSchedule(trip,12350,0,4.0625,true,true);
    check(causalPrefix(fixed,PrefixStage::BeforeInput,time,0)==causalPrefix(shifted,PrefixStage::BeforeInput,time,0),"moving a future release cannot change the executed prefix before its click");
    check(fixed[1].time>time&&shifted[1].time>time,"Trip outlier is not a release preceding the tested click");
    // The same applies to the auto-carry rule when a click passes a short tap.
    trip.inputs[1].frame=12372;
    for(int offset=0;offset<=20;++offset){
        auto a=trialSchedule(trip,12350,0,offset,false,true),b=trialSchedule(trip,12350,0,offset,true,true);
        check(causalPrefix(a,PrefixStage::BeforeInput,time,0)==causalPrefix(b,PrefixStage::BeforeInput,time,0),"short-tap carry never moves the history before c1");
    }
    IntegrityPlayers reference{},actual{};reference[0]={true,17264.181640625,105,0,0,0,1};actual=reference;
    PrefixAudit audit;PrefixScope scope{"Trip A",123,173};
    // Schedule indices in this reduced fixture are local; scope.input must too.
    scope.input=0;
    check(!audit.observe(scope,fixed,PrefixStage::BeforeInput,time,reference),"first valid state establishes a local witness without adding a trial");
    actual[0].x=17263.2421875;
    auto failure=audit.observe(scope,shifted,PrefixStage::BeforeInput,time,actual);
    check(failure&&failure->field=="x","same-prefix guard rejects the recorded 0.939453125 X mismatch before the future release");
    auto other=scope;other.macro="Trip A no buffer";
    check(!audit.observe(other,shifted,PrefixStage::BeforeInput,time,actual),"different macros are never forced to share a pre-click X");
    other=scope;other.checkpoint=124;
    check(!audit.observe(other,shifted,PrefixStage::BeforeInput,time,actual),"a rebuilt checkpoint starts a fresh witness scope");
    other=scope;other.cbf=true;
    check(!audit.observe(other,shifted,PrefixStage::BeforeInput,time,actual),"multi-window native seeds and CBF refinement use separate physics-route witnesses");
    audit.reset();actual=reference;actual[0].x+=.001;
    check(!audit.observe(scope,fixed,PrefixStage::FrameStart,12374,reference)&&!audit.observe(scope,shifted,PrefixStage::FrameStart,12374,actual),"float position noise below the local tolerance is accepted");
    actual=reference;actual[0].flags^=1;
    check(audit.observe(scope,fixed,PrefixStage::FrameStart,12374,actual).has_value(),"changed ground/split decision flags are rejected before CBF updates");
    actual=reference;actual[1]={true,0,0,0,0,0,0};
    check(comparePrefixPlayers(reference,actual).has_value(),"dual player activation is part of the causal state");
    actual=reference;actual[0].vy=std::numeric_limits<double>::quiet_NaN();
    check(comparePrefixPlayers(actual,actual).has_value(),"nonfinite first witnesses cannot legitimize later trials");
    actual=reference;actual[0].x-=1;
    check(!audit.observe(scope,fixed,PrefixStage::BeforeInput,time+1,actual),"a different click timestamp has its own expected state");
    std::vector<ScheduledInput> history{{9,0,true},{10,0},{10,1},{10,2}};
    auto prefix=causalPrefix(history,PrefixStage::BeforeInput,10,2);
    check(prefix.size()==2&&std::get<0>(prefix[0])==0&&std::get<0>(prefix[1])==1,"same-time events retain queue order and judgment markers never enter history");
    PrefixAudit past;scope.input=2;
    check(!past.observe(scope,history,PrefixStage::BeforeInput,10,reference),"past input witness can be stored");
    history[1].time=9;
    check(!past.observe(scope,history,PrefixStage::BeforeInput,10,actual),"accurate/optimize changed earlier inputs have a different causal prefix");

    double begin=625000.,end=begin+1./240.,stamp=cbfPlaybackTimestamp(begin,end,.723574696689);
    auto accepted=cbfRecordedTime(12374,begin,end,1,stamp);
    auto matches=[&](Frame frame,double captured,double now,double input,bool mid,CbfEventTime result){return cbfQueuedClockMatches(12374,begin,end,stamp,frame,captured,now,1,mid,input,result);};
    check(matches(12374,begin,end,stamp,true,accepted),"verified CBF callback matches its original queued fraction");
    check(!matches(12374,begin+1./240.,end,stamp,true,accepted),"capturing lastFrameTime after buildStepQueue overwrites it is rejected");
    check(!matches(12373,begin,end,stamp,true,accepted)&&!matches(12374,begin,end+1./240.,stamp,true,accepted),"stale scheduler frame and wrong interval are rejected");
    check(!matches(12374,begin,end,stamp+.0001,true,accepted),"a foreign same-button command cannot consume the expected event");
    check(!matches(12374,begin,end,stamp,false,accepted),"integer/native fallback delivery cannot pass as a scheduled CBF substep");
    accepted.fraction=0;
    check(!matches(12374,begin,end,stamp,true,accepted),"a fractional input cannot silently execute on its integer boundary");
    check(!cbfSameClock(NAN,NAN)&&!cbfSameClock(begin,begin+1./240.),"clock comparison rejects NaNs and one-frame shifts");
}
void ppfFinalPrefixRecovery(){
    // Captured v1.36 PPF #647 failure: both source +0 controls complete the
    // route, but the restored -15 linked probe changes pose before input.
    IntegrityPlayers observed{},restored{};
    observed[0]={true,42226.515625,98.99951171875,0,155.29449462890625,155.29449462890625,1};
    restored[0]={true,42226.515625,99,0,189.4856719970703,189.4856719970703,1};
    auto difference=comparePrefixPlayers(observed,restored);
    check(difference&&difference->field=="rotation","recorded PPF last-input rotation mismatch stays invalid despite subpixel position tolerance");
    RecoveryBudget recovery;
    std::string key="cbf-fast-swa-F15:646";
    check(recovery.next(key,true,true)==RecoveryBudget::Rebuild,"first CBF integrity failure rebuilds one checkpoint");
    check(recovery.next(key,true,true)==RecoveryBudget::OriginTrials,"repeated CBF checkpoint failure switches this input to fresh origin trials");
    check(recovery.next(key+":comparison",true,true)==RecoveryBudget::Rebuild,"comparison has an independent bounded recovery domain");
    check(recovery.next("cbf-fast-swa-F15:648",true,true)==RecoveryBudget::Rebuild,"fallback for one input does not enable full origin trials for the next input");
    check(recovery.next(key,true,true)==RecoveryBudget::Stop,"inconsistency on fresh origin trials cannot retry forever or become an alive/dead observation");
    check(recovery.next(key,true)==RecoveryBudget::Rebuild,"ordinary CBF baseline reference recovery remains separate from integrity recovery");
    Macro macro;macro.last=30456;macro.inputs={event(29907,false),event(29971,true),event(29990,false)};
    auto solo=trialSchedule(macro,0,1,-15,false,true),linked=trialSchedule(macro,0,1,-15,true,true);
    check(solo[1].time==29956&&linked[1].time==29956&&solo[2].time==29990&&linked[2].time==29975,"fresh-prefix recovery preserves the exact solo/linked candidate schedules");
    PrefixAudit originAudit;PrefixScope family{"PPF full new",0,1,true};
    check(!originAudit.observe(family,solo,PrefixStage::FrameStart,29956,restored),"fresh origin family establishes a new valid witness after discarding the bad checkpoint family");
    check(!originAudit.observe(family,linked,PrefixStage::FrameStart,29956,restored),"independently rebuilt consistent prefixes can measure both release variants");
    check(originAudit.observe(family,linked,PrefixStage::FrameStart,29956,observed).has_value(),"recreating native checkpoint addresses cannot hide a renewed mismatch in the origin family");
    check(horizonTime(macro,1,true,-15)==30456,"virtual recording-end survival is unchanged by the recovery route");
}
void cbfFocusResumeRegression(){
    // Saved v1.31 failure: #93 endpoint at f4487.97265625. Its timestamp and
    // interval are valid, but a focus-rearmed first frame delivers natively.
    double begin=1119492.2661596,end=1119492.2703263;
    double timestamp=cbfPlaybackTimestamp(begin,end,.97265625);
    auto accepted=cbfRecordedTime(4487,begin,end,1,timestamp);
    check(std::abs(accepted.fraction-.97265625)<1e-6,"captured background failure has a valid representable interior timestamp");
    check(!cbfQueuedClockMatches(4487,begin,end,timestamp,4487,begin,end,1,false,0,{4487,0,true}),"a native fallback remains invalid even when the button identity and interval match");
    bool started=true,requested=false,nativePrimed=true;
    Frame frame=4487;double replayBudget=1./240.;int commands=0,actionTicks=0;
    check(!cbfPrimeRequired(started,requested,nativePrimed),"steady foreground ticks do not add priming callbacks");
    nativePrimed=false; // CBF onFrameStart when GetFocus is null
    check(cbfPrimeRequired(started,requested,nativePrimed),"mid-run focus loss requires priming even without checkpoint warmup");
    // Production queues no macro events in this branch, skips gameplay and
    // pauses action targets. Native buildStepQueue consumes only firstFrame.
    if(cbfPrimeRequired(started,requested,nativePrimed)){nativePrimed=true;requested=false;}
    check(frame==4487&&replayBudget==1./240.&&commands==0&&actionTicks==0,"priming neither spends replay time nor advances physics/actions nor loses a pending endpoint");
    check(!cbfPrimeRequired(started,requested,nativePrimed),"the next scheduler callback executes the original pending physics tick");
    ++commands;++actionTicks;++frame;replayBudget-=1./240.;
    check(commands==1&&actionTicks==1&&frame==4488&&replayBudget==0,"replay budget of one tick still delivers one tick after background priming");
    for(int outer=0;outer<5;++outer){
        nativePrimed=false; // still background: rearmed once per pollEvents
        check(cbfPrimeRequired(true,false,nativePrimed),"repeated background outer frames each re-prime safely");
        nativePrimed=true;check(!cbfPrimeRequired(true,false,nativePrimed),"priming does not starve the simulated ticks inside a scheduler batch");
    }
    check(cbfPrimeRequired(true,true,true)&&!cbfPrimeRequired(false,true,false),"checkpoint warmup remains mandatory while unstarted gameplay initialization is not suppressed");
}
void editorWindowPresentation(){
    Macro macro;macro.level="recorded-revision";macro.last=200;
    for(int i=0;i<6;++i){auto input=event(20+25*i,i%2==0);input.x=100.f+20*i;input.y=50.f+i;macro.inputs.push_back(input);}
    Profile profile;profile.config={10,true,true};profile.hash="macro";profile.level="measured-revision";profile.results.resize(6);
    for(std::size_t i=0;i<profile.results.size();++i){auto& row=profile.results[i];row.index=i;row.complete=true;row.windows={{-1,1.6,2.6,false,false,true}};}
    profile.results[0].releaseComparison=ReleaseComparison{false,{},{{-2,1.5,3.5,false,false,true}}};
    profile.results[1].hasPosition=true;profile.results[1].x=123.25f;profile.results[1].y=321.5f;
    profile.results[2].ignored=true;
    profile.results[3].windows={{-5,6,11,false,false,true}};
    profile.results[4].complete=false;
    profile.results[5].accurateWidth=21;
    auto actual=encodeProfile(profile,macro).dump();
    auto markers=windowMarkers(profile,macro);
    check(markers.size()==2&&markers[0].index==0&&markers[1].index==1,"editor shows completed eligible windows only, excluding ignored/above-F/partial/provisional accurate rows");
    check(markers[0].down&&!markers[1].down&&markers[0].x==100&&markers[1].x==123.25f&&markers[1].y==321.5f,"shared marker data preserves click/release shape and measured-position fallback");
    check(markers[0].label=="2.60"&&markers[0].comparisonLabel=="2.60;3.50"&&markers[0].width==2.6,"presentation retains two-decimal comparison labels and raw CBF width for rounded feedback colors");
    WindowOverlay latest{"editor:7",profile.level,"profile-A",markers};
    auto stored=matjson::parse(encodeWindowOverlay(latest).dump()).unwrap();
    check(decodeWindowOverlay(stored,"editor:7")==latest,"latest editor presentation survives restart without needing the macro/measurement file loaded");
    bool rejected=false;try{decodeWindowOverlay(stored,"editor:8");}catch(...){rejected=true;}check(rejected,"another level cannot reuse the latest overlay");
    auto invalid=stored;invalid["markers"].push(invalid["markers"][0]);rejected=false;
    try{decodeWindowOverlay(invalid,"editor:7");}catch(...){rejected=true;}check(rejected,"duplicate input markers are rejected");
    invalid=stored;invalid["markers"][0]["width"]=-1;rejected=false;
    try{decodeWindowOverlay(invalid,"editor:7");}catch(...){rejected=true;}check(rejected,"invalid feedback widths do not reach the renderer");
    invalid=stored;invalid["markers"][0]["x"]=1e100;rejected=false;
    try{decodeWindowOverlay(invalid,"editor:7");}catch(...){rejected=true;}check(rejected,"nonfinite marker positions cannot enter editor rendering");
    latest.source="new-run";latest.markers.clear();
    auto empty=decodeWindowOverlay(matjson::parse(encodeWindowOverlay(latest).dump()).unwrap(),"editor:7");
    check(empty.markers.empty()&&empty.source=="new-run","a newly started empty run is a valid latest view and does not resurrect older windows");
    profile.results[4].complete=true;profile.results[5].accurateWidth=4;
    latest.markers=windowMarkers(profile,macro);
    check(latest.markers.size()==4&&latest.markers[2].index==4&&latest.markers[3].index==5,"completed portions of an interrupted run can progressively replace the editor view");
    profile.results[0].display="4*";auto edited=windowMarkers(profile,macro);
    check(edited[0].label=="4*"&&edited[0].width==4,"manual label and star overrides carry into editor presentation without changing actual geometry");
    profile.results[0].customLabel="Hold / release? <5*>; any text!";
    edited=windowMarkers(profile,macro);
    check(edited[0].label==profile.results[0].customLabel&&edited[0].comparisonLabel==edited[0].label,"custom text replaces the entire marker label including optional comparison text");
    check(format(profile.results[0],true)=="4*"&&format(profile.results[0],true,true)=="4*;3.5"&&edited[0].width==4,"custom marker text leaves numeric editing, colors, sound and statistics widths intact");
    latest.markers=edited;
    check(decodeWindowOverlay(matjson::parse(encodeWindowOverlay(latest).dump()).unwrap(),"editor:7")==latest,"custom text survives persisted editor overlays");
    profile.results[0].customLabel="1";
    check(windowMarkers(profile,macro)[0].width==4,"numeric-looking custom text does not change numeric feedback");
    profile.results[0].customLabel=" ";
    check(windowMarkers(profile,macro)[0].label==" ","nonempty whitespace text is preserved rather than replaced by a number");
    profile.results[0].customLabel.clear();
    check(windowMarkers(profile,macro)[0].label=="4*","clearing custom text restores the numeric label");
    profile.results[0].display.clear();profile.results[4].complete=false;profile.results[5].accurateWidth=21;
    check(encodeProfile(profile,macro).dump()==actual,"building and serializing editor overlays never modifies actual measurement data");
}
void boundaries(){
    Macro m; m.first=0;m.last=100;m.inputs={event(1,true),event(4,true),event(4,false),event(7,false),event(99,true)};
    auto b=intervals(m,10,false,29);
    check(b[0].lo==-1&&b[0].hi==1,"start bound and two-frame clearance before second-next");
    check(b[0].right==1&&b[1].left==-2,"late click reserves its following input while previous clearance stays one frame");
    check(b[1].hi==1&&b[2].lo==1,"late clicks reserve space before second-next while releases keep their previous-input bound");
    auto old=intervals(m,10,false,13);
    check(old[0].right==1.5&&old[1].left==-1.5&&old[1].hi==0&&old[2].lo==0,"historical solver13 keeps exact midpoint domains");
    check(b[0].effective&&b[1].effective&&b[2].effective&&!b[3].effective,"repeated input semantics");
    check(b[4].hi==0,"exclusive level end");
    auto packed=intervals(m,10);
    check(packed[0].lo==-1&&packed[0].hi==10&&packed[2].lo==-4&&packed[2].hi==10&&packed[3].effective&&packed[4].hi==0,"packed bounds use F and the recording limits for every source input");
    check(holdingBefore(m,4)[0][0],"holding before events at checkpoint");
    check(!holdingBefore(m,5)[0][0],"same-frame click then release ends holding");
    check(nextKind(m,0,false)==2,"first release after repeated click");
    check(nextKind(m,2,true)==4,"first click after repeated release");
    check(horizon(m,0)==99&&horizon(m,2)==99,"click/release horizons");
    m.initial[0][0]=true;m.inputs={event(0,false)};
    check(intervals(m,10)[0].effective,"initially held release is effective");
    m.inputs={event(5,true),event(4,false)};check(!validate(m).empty(),"reject unsorted events");
}
void oracle(){
    // Every possible connected window around zero, including all clipped
    // bounds and F endpoints. Compare the optimized solver to an oracle.
    for(int F=1;F<=12;++F)for(int lo=-F;lo<=0;++lo)for(int hi=0;hi<=F;++hi)
    for(int left=lo;left<=0;++left)for(int right=0;right<=hi;++right){
        Bounds b{double(lo),double(hi),lo,hi,true};IntegerPlan p(b,F,true);int attempts=0;
        while(auto f=p.next()){check(++attempts<=2*F+1,"SWA terminates");p.accept(*f>=left&&*f<=right);}
        bool wide=(lo==-F&&left==-F)||(hi==F&&right==F);
        check(p.wide()==wide,"full endpoint skipping");
        if(!wide){auto w=segments(p.outcomes,b,F);check(w.size()==1&&w[0].left==left&&w[0].right==right&&w[0].width==right-left+1,"SWA equals exhaustive connected oracle");}
    }
    Bounds b{-5,5,-5,5,true};IntegerPlan p(b,5,false);
    while(auto f=p.next())p.accept(*f<=-3||(*f>=-1&&*f<=1)||*f==4);
    auto w=segments(p.outcomes,b,5);check(w.size()==3,"detect disjoint windows");
    Measurement r;r.complete=true;r.windows=w;
    check(format(r,false)==">3+3+1","automatic multi-window labels omit stars while preserving geometry");
    r.display="123";check(format(r,false)=="123"&&r.windows[1].width==3,"override preserves actual measurement");
}
void neighbourBoundaries(){
    Macro m;m.last=100;m.inputs={event(10,true),event(16,false),event(30,true)};
    auto b=intervals(m,10,false,29);
    check(b[0].lo==-10&&b[0].hi==10&&b[1].lo==-5&&b[1].hi==10,"late clicks may carry the next input while release bounds retain neighbour clearance");
    InputPair pair{0,1,2,30};
    check(pairTimingLegal(m,pair,5,0)&&pairTimingLegal(m,pair,0,-5),"each individually expanded edge remains legal");
    check(!pairTimingLegal(m,pair,5,-5)&&pairTimingLegal(m,pair,3,-3),"combined pair offsets cannot reverse order and may meet in the same frame");
    check(pairTimingLegal(m,pair,3,-2),"joint offsets can still leave a gap");
    m.inputs={event(10,true),event(11,false),event(12,true)};b=intervals(m,10,false,29);
    check(b[1].left==0&&b[1].right==0,"one-frame gaps on both sides give a single legal native frame");
    m.inputs={event(10,true),event(10,false),event(10,true)};b=intervals(m,10,false,29);
    check(b[1].left>b[1].right,"incompatible simultaneous neighbours give an empty domain");
    m.inputs={event(10,true),event(14,false),event(30,true)};
    m.inputs[0].fraction=.25;m.inputs[1].fraction=.75;
    b=intervals(m,10,true,29);
    check(b[0].right==10&&b[1].left==-3.5,"CBF late clicks may pass their successor; previous clearance remains one full frame");
    auto domain=referenceDomain(m,1,true,29);
    check(domain.left==-3.5&&domain.right==14.25,"CBF alternate references share the same neighbour clearance");
    Profile old;old.solverVersion=13;old.hash="old";old.config={10,true,false};old.results.resize(3);
    auto historical=intervals(m,10,false,13);auto& row=old.results[1];row.index=1;row.complete=true;
    row.outcomes.assign(21,Outside);for(int x=historical[1].lo;x<=historical[1].hi;++x)row.outcomes[x+10]=Dead;
    row.outcomes[10]=Alive;row.windows={{0,0,1,false,false,true}};
    auto loaded=decodeProfile(matjson::parse(encodeProfile(old,m).dump()).unwrap(),m,"old");
    check(loaded.solverVersion==13&&loaded.results[1].complete,"historical profiles validate against their original midpoint domains");
}
void packedInputOrder(){
    constexpr int F=10;
    Macro m;m.level="level";m.last=100;m.inputs={event(20,true),event(23,false),event(50,true),event(53,false),event(90,true)};
    auto bounds=intervals(m,F);
    check(bounds[0].right==10&&bounds[1].left==-10&&bounds[1].right==10,"click and release have the same full search limits");
    auto time=[](auto const& schedule,std::size_t index){auto event=std::find_if(schedule.begin(),schedule.end(),[&](auto const& s){return s.index==index;});if(event==schedule.end())throw std::runtime_error("missing scheduled event");return event->time;};
    auto schedule=trialSchedule(m,0,0,10);
    check(time(schedule,0)==30&&time(schedule,1)==30&&time(schedule,2)==50&&trialTimingLegal(m,0,10),"late click and crossed release are dispatched in the same tick");
    schedule=trialSchedule(m,0,0,2);check(time(schedule,1)==23,"one-frame gap equality leaves successor unchanged");
    schedule=trialSchedule(m,0,0,3);check(time(schedule,1)==23,"equal times preserve the source release timestamp");
    schedule=trialSchedule(m,0,0,-2);check(time(schedule,0)==18&&time(schedule,1)==23,"early clicks retain the original successor time");
    schedule=trialSchedule(m,0);check(time(schedule,0)==20&&time(schedule,1)==23,"normal playback never carries events");
    schedule=trialSchedule(m,0,0,10,true);check(time(schedule,1)==33,"same-offset linked release keeps its longer hold when already legal");
    check(!releaseSearchLegal(m,0,10,5,bounds)&&releaseSearchLegal(m,0,10,8,bounds),"independent release candidates keep their exact y and cannot collapse onto one carried time");
    InputPair pair{0,2,4,90};schedule=pairSchedule(m,0,pair,10,5);
    check(time(schedule,0)==30&&time(schedule,1)==30&&time(schedule,2)==55&&time(schedule,3)==55&&pairTimingLegal(m,pair,10,5),"each explicit pair offset packs the intervening events without extra spacing");
    check(!pairTimingLegal(m,InputPair{0,1,2,50},10,0)&&pairTimingLegal(m,InputPair{0,1,2,50},10,7),"explicit pair offsets may match and cannot reverse");
    m.inputs[2].frame=27;bounds=intervals(m,F);
    schedule=trialSchedule(m,0,0,10);
    check(bounds[0].hi==10&&time(schedule,0)==30&&time(schedule,1)==30&&time(schedule,2)==30,"a late shift packs the entire crossed cluster");
    schedule=trialSchedule(m,17,2,-10);
    check(time(schedule,0)==17&&time(schedule,1)==17&&time(schedule,2)==17&&schedule.front().index==0,"an early shift pulls crossed inputs onto the checkpoint tick in source order");
    auto wave=m;
    wave.inputs={event(1400,true),event(1411,false),event(1412,false),event(1441,true)};
    wave.last=1500;
    auto waveBounds=intervals(wave,11,true);
    auto waveProbe=trialSchedule(wave,1400,1,5.125,false,true);
    check(waveBounds[1].right==11&&time(waveProbe,1)==1416.125&&time(waveProbe,2)==1416.125&&time(waveProbe,3)==1441,
        "a close redundant release no longer clips the positive edge of the preceding wave release");
    m.inputs.resize(2);m.last=26;bounds=intervals(m,F);
    check(bounds[0].hi==5&&trialTimingLegal(m,0,5)&&!trialTimingLegal(m,0,6),"the packed group can use the last recorded native tick");
    m.cbf=true;m.version=4;m.last=100;m.inputs={event(20,true),event(22,false),event(26,true)};m.inputs[0].fraction=.25;m.inputs[1].fraction=.125;m.inputs[2].fraction=.875;
    bounds=intervals(m,F,true);check(bounds[0].right==10,"CBF offsets can cross multiple events");
    schedule=trialSchedule(m,0,0,8.625,false,true);
    check(time(schedule,0)==28.875&&time(schedule,1)==28.875&&time(schedule,2)==28.875&&trialTimingLegal(m,0,8.625,false,true),"CBF keeps equal timestamps in macro order without rounding or adding a tick");
    check(settledTrialHorizon(27,28.875,100)==29&&settledTrialHorizon(28.875,28.875,100,.25)==29.25&&settledTrialHorizon(33,28.875,100)==33,"survival extends through a packed tick only when the normal judgment would omit it");
    auto old=intervals(m,F,true,14);check(old[0].right==.875,"solver14 files retain their historical immediate-neighbour boundary");

    // Sweep scheduler output in both directions on both precision routes.
    for(bool continuous:{false,true})for(int gap=1;gap<=8;++gap)for(int tail=1;tail<=8;++tail){
        Macro sweep;sweep.version=continuous?4:3;sweep.cbf=continuous;sweep.last=80;
        sweep.inputs={event(20,true),event(20+gap,false),event(20+gap+tail,true)};
        if(continuous){sweep.inputs[0].fraction=.125;sweep.inputs[1].fraction=.375;sweep.inputs[2].fraction=.625;}
        for(std::size_t target=0;target<sweep.inputs.size();++target)for(int offset=-F;offset<=F;++offset){
            auto trial=trialSchedule(sweep,0,target,offset,false,continuous);
            double requested=inputTime(sweep.inputs[target],continuous)+offset;
            check(trial.size()==3&&trialTimingLegal(sweep,target,offset,false,continuous),"every generated offset is executable inside its expanded domain");
            for(std::size_t i=0;i<trial.size();++i){
                double original=inputTime(sweep.inputs[i],continuous);
                double expected=i<target?std::min(original,requested):i>target?std::max(original,requested):requested;
                check(trial[i].index==i&&trial[i].time==expected,"pack only crossed events and retain every input's original ordinal");
            }
        }
    }

    m.cbf=false;m.version=3;m.inputs={event(20,true),event(23,false),event(50,true)};
    m.optimization=OptimizationProgress{};m.optimization->level=m.level;m.optimization->sourceHash="source";m.optimization->workingHash="working";
    auto select=[&](std::size_t input,Frame before,int offset){std::vector<int> r(21);r[F+offset]=5;OptimizationStep s;s.input=input;s.before=before;s.after=before+offset;s.offset=s.left=s.right=offset;s.r=r;return s;};
    auto candidate=optimizationCandidate(m,0,10,F);auto step=select(0,20,10);step.packed=packedTimingChanges(m,candidate,0);
    check(candidate.inputs[0].frame==30&&candidate.inputs[1].frame==30&&m.inputs[1].frame==23,"optimize candidate applies the same packed schedule as its trial");
    auto committed=optimizationCommit(candidate,step);
    auto next=optimizationCandidate(committed,1,-1,F);auto second=select(1,30,-1);
    second.packed=packedTimingChanges(committed,next,1);committed=optimizationCommit(next,second);
    auto decoded=decodeMacro(matjson::parse(encodeMacro(committed).dump()).unwrap());
    check(decoded.optimization==committed.optimization&&decoded.inputs[0].frame==29&&decoded.inputs[1].frame==29&&decoded.optimization->next==2,"a later optimization can pack a previously processed input and still hot start");
    check(optimizationPrefixKey(m,30,m.level)!=optimizationPrefixKey(committed,30,m.level),
        "a saved checkpoint after an input actually packed earlier has a different prefix");
    auto rebased=optimizationRebase(m,0,5,false);
    check(rebased.inputs[0].frame==25&&rebased.inputs[1].frame==25&&rebased.optimization->rebases[0].packed==std::vector<FollowingShift>{{1,23,25}},"optimize reference recovery commits the same automatic successor shift as its trial");
    candidate=optimizationCandidate(rebased,0,2,F);step=select(0,25,2);step.packed=packedTimingChanges(rebased,candidate,0);
    committed=optimizationCommit(candidate,step);decoded=decodeMacro(matjson::parse(encodeMacro(committed).dump()).unwrap());
    check(decoded.optimization==committed.optimization,"reference rebase and normal midpoint carry changes compose in chronological history");
    auto sameTick=m;sameTick.inputs[1].frame=20;
    auto carriedLinked=optimizationRebase(sameTick,0,5,true);
    auto restoredLinked=decodeMacro(matjson::parse(encodeMacro(carriedLinked).dump()).unwrap());
    check(restoredLinked.inputs[1].frame==25&&restoredLinked.optimization->rebases[0].packed.empty()&&restoredLinked.optimization->rebases[0].release==1,"a same-tick linked release keeps its timestamp and is recorded once");
    auto bad=encodeMacro(committed);bad["optimization"]["steps"][0]["packed-shifts"][0]["before"]=29;bool rejected=false;
    try{decodeMacro(bad);}catch(...){rejected=true;}check(rejected,"broken carried-input history cannot silently hot start");

    std::vector<double> saved{-35,12,3};auto active=measurementCenters(saved,1);
    check(active==std::vector<double>({0,12,0})&&measurementCenters(saved).empty(),"per-input CBF corrections cannot contaminate an origin replay or another input's prefix");
    schedule=trialSchedule(m,0,1,-.5,false,true,active);
    check(time(schedule,0)==20&&time(schedule,1)==34.5&&time(schedule,2)==50,"local CBF reference keeps all earlier and later source times intact");
    check(horizonTime(m,1,true,-2)==48,"local CBF control uses the original successor horizon");
    schedule=trialSchedule(m,0,0,0,false,true,measurementCenters({20,12,3},0));
    check(time(schedule,0)==40&&time(schedule,1)==40&&time(schedule,2)==50,"an advancing local reference carries crossed events to the selected timestamp");
    Profile historical;historical.solverVersion=14;historical.config={10,true,true};historical.hash="historical";historical.level=m.level;historical.pathDistance=120;
    auto readOld=decodeProfile(matjson::parse(encodeProfile(historical,m).dump()).unwrap(),m,"historical");
    check(readOld.solverVersion==14&&!profileResumeIssue(readOld,"historical",historical.config,m.level,120).empty(),"previous solver profiles remain readable but cannot seed the new boundary/reference protocol");
    Profile zero;zero.config={F,true,false,true};zero.results.resize(m.inputs.size());
    zero.results[0].complete=true;
    PairMeasurement failed;failed.pair={0,{}, {},m.last};failed.r.assign(2*F+1,0);failed.value=accurateCalc(failed.r,F);
    applyPairWidths(zero.results,failed,F);
    auto markers=windowMarkers(zero,m,false);
    check(markers.size()==1&&markers[0].width==0&&format(zero.results[0],false)=="0"&&windowHistogram(zero.results,F)[0]==1,
        "a measured zero survives visibility, display and statistics");
}
void recording(){
    Recorder r;r.macro.first=0;r.macro.last=100;
    r.macro.inputs={event(10,true),event(20,false),event(30,true),event(40,false)};
    r.enter(0);r.enter(12);check(r.macro.inputs.size()==3&&r.macro.inputs.front().frame==20,"forward traversal erases crossed stale events without new input");
    r.add(event(12,true));r.add(event(12,true));r.add(event(12,false));
    check(r.macro.inputs.size()==6,"same-frame events retained in order");
    r.rewind();r.enter(12);check(r.macro.inputs.size()==3,"respawn erases reached frame exactly once");
    r.add(event(12,true));r.enter(32);check(r.macro.inputs.size()==2,"checkpoint continuation erases stale future as reached");
    r.finish(33,false);check(r.macro.inputs.size()==1&&r.macro.last==33,"stop truncates unreached future tail");
    check(validate(r.macro).empty(),"recorded branch validates");
}
void continuous(){
    for(int steps=10;steps<=20;++steps){
        ContinuousPlan plan(Bounds{-20,20,-20,20,true},20,steps);int count=0;
        while(auto x=plan.next()){++count;plan.accept(*x>=-3.1234567&&*x<=5.7654321);}
        check(count==2+2*steps,"each configured precision executes exactly its bisection count per side");
        check(std::abs(plan.window().width-8.8888888)<=std::ldexp(20.,-steps),"configured boundary precision has the expected error bound");
        double guard=cbfBoundaryGuard(steps);
        check(guard==1./double(std::uint64_t(1)<<(steps-2)),"guard uses 1/2^(iterations-2) exactly");
        for(double begin:{1.,125000.12345,100000000.}){
            double end=begin+1./240.;
            auto time=cbfPlaybackTimestamp(begin,end,guard/2,steps);
            check(time>begin&&time<end&&std::abs((time-begin)/(end-begin)-guard)<4e-6,"all configured guards retain an interior timestamp at realistic uptimes");
            check(cbfPlaybackTimestamp(begin,end,.25,steps)==begin+(end-begin)*.25,"changing precision does not alter ordinary input fractions");
        }
    }
    check(cbfBoundaryGuard(10)==1./256.&&cbfBoundaryGuard(16)==1./16384.&&cbfBoundaryGuard(20)==1./262144.,"guard examples match the requested formula");
    for(int steps:{9,21}){
        bool rejected=false;try{ContinuousPlan bad(Bounds{-10,10,-10,10,true},10,steps);}catch(...){rejected=true;}
        check(rejected,"out-of-range bisection counts are rejected");
    }
    for(int radius:{1,4,10,20})for(double left:{-9.23,-3.18,-.04,0.})for(double right:{0.,.14,2.97,9.81}){
        Bounds b{-double(radius),double(radius),-radius,radius,true};ContinuousPlan p(b,radius);int attempts=0;
        while(auto t=p.next()){check(++attempts<=2+2*CbfBisectionSteps,"CBF SWA uses at most two endpoints and the configured bisections per side");p.accept(*t>=left&&*t<=right);}
        bool wide=left<=-radius||right>=radius;check(p.wide()==wide,"CBF full endpoints skip large windows");
        if(!wide){auto w=p.window();check(std::abs(w.left-left)<=radius/4096.&&std::abs(w.right-right)<=radius/4096.,"twelve CBF bisections locate both boundaries");check(w.width>=0,"CBF continuous duration");}
    }
    Bounds clipped{-1.5,2.5,-1,2,true};ContinuousPlan p(clipped,10);
    while(auto t=p.next())p.accept(true);
    check(!p.wide()&&p.window().width==4,"live midpoint endpoints are clipped, not full F endpoints");
    Bounds zero{0,0,0,0,true};ContinuousPlan z(zero,10);
    check(!z.next()&&z.window().width==0,"zero-length continuous search terminates");
    check(validDisplay(">3+2.50*+1")&&validDisplay("")&&!validDisplay("-1")&&!validDisplay("3+")&&!validDisplay("..."),"validate visual override expressions");
    check(displayWidth(">3+2.50*+1")==2.5,"override color uses starred segment");
}
void cbfFreshCheckpointRegression(){
    CbfCheckpointGate gate;
    check(!gate.take(0,0,true,true,false),"voluntary origin rebuilds default off");
    gate.reset(true);
    Bounds bounds{-10,10,-10,10,true};ContinuousPlan initial(bounds,10);
    auto sample=initial.next();check(sample==-10&&!initial.endpointsComplete(),"offered early endpoint is not an observed endpoint");
    initial.accept(false);sample=initial.next();
    check(sample==10&&!initial.endpointsComplete()&&!gate.take(0,0,true,initial.endpointsComplete(),initial.wide()),"wait for the late endpoint result before requesting an origin replay");
    initial.accept(false);sample=initial.next();
    check(sample==-5&&initial.endpointsComplete()&&gate.take(0,0,true,initial.endpointsComplete(),initial.wide()),"retained input requests one rebuild before the first binary trial executes");
    ContinuousPlan rebuilt(bounds,10);int endpoints=0;
    while(auto t=rebuilt.next()){
        check(!gate.take(0,0,true,rebuilt.endpointsComplete(),rebuilt.wide()),"rebuilt and comparison plans cannot loop into another voluntary origin pass");
        if(std::abs(*t)==10)++endpoints;
        rebuilt.accept(*t>=-2.3&&*t<=1.4);
    }
    check(endpoints==2&&std::abs(rebuilt.window().width-3.7)<.02,"fresh measurement repeats both preliminary endpoints and estimates its own window");
    ContinuousPlan wide(bounds,10);wide.next();wide.accept(true);wide.next();
    check(wide.wide()&&!gate.take(1,0,true,wide.endpointsComplete(),wide.wide()),"wide first endpoint bypasses the forced origin pass");
    check(gate.take(1,0,true,true,false),"a skipped probe does not consume this input's later comparison rebuild");
    check(gate.take(0,1,true,true,false)&&!gate.take(0,1,true,true,false),"a changed reference may rebuild once again");
    ContinuousPlan zero(Bounds{0,0,0,0,true},10);check(!zero.next()&&zero.endpointsComplete()&&gate.take(2,0,true,zero.endpointsComplete(),false),"zero bounds finish the screen and still get a fresh snapshot");
    ContinuousPlan clipped(Bounds{0,2.5,0,2,true},10);sample=clipped.next();
    check(sample==2.5&&!clipped.endpointsComplete(),"implicit +0 early bound cannot prematurely complete a clipped screen");
    clipped.accept(true);check(!clipped.next()&&clipped.endpointsComplete()&&!clipped.wide(),"alive clipped edges do not count as full +/-F wide probes");
    check(gate.take(3,0,false,false,false),"multi has no wide screen and rebuilds before every measured input");
    gate.reset(true);check(gate.take(0,0,true,true,false),"a new Run may refresh the same missing input again");
    gate.reset(false);check(!gate.take(4,0,false,true,false),"disabled option does not change either SWA route");

    Macro macro;macro.level="revision";macro.last=100;macro.inputs={event(20,true),event(40,false)};
    Profile normal;normal.config={10,true,true};normal.hash="source";normal.level=macro.level;normal.pathDistance=120;
    auto fresh=normal;fresh.config.freshCbf=true;
    check(fresh.config.key()=="cbf-fast-swa-F10-fresh-b16"&&normal.config.key()=="cbf-fast-swa-F10-b16","fresh protocol gets a separate identity while default caches keep their keys");
    check(profileFileName(fresh.hash,fresh.config,fresh.level)!=profileFileName(normal.hash,normal.config,normal.level),"default and fresh policies cannot overwrite or reuse each other's cache");
    auto stored=matjson::parse(encodeProfile(fresh,macro).dump()).unwrap();
    auto loaded=decodeProfile(stored,macro,normal.hash,macro.level);
    check(loaded.config==fresh.config&&loaded.pathDistance==120&&loaded.results.size()==2&&!loaded.results[0].complete,"policy survives round trip without saving unfinished windows or changing distance");
    check(!profileResumeIssue(loaded,normal.hash,normal.config,macro.level,120).empty()&&profileResumeIssue(loaded,normal.hash,fresh.config,macro.level,120).empty(),"hot start must match the fresh-checkpoint policy");
    stored.erase("fresh-cbf-checkpoint");check(!decodeProfile(stored,macro,normal.hash).config.freshCbf,"old profiles default to the previous checkpoint policy");
    stored["fresh-cbf-checkpoint"]=true;stored["mode"]="fast";bool rejected=false;
    try{decodeProfile(stored,macro,normal.hash);}catch(...){rejected=true;}
    check(rejected,"a native profile cannot claim CBF checkpoint freshness");
}
void cbfCheckpointDiagnostics(){
    Bounds bounds{-20,20,-20,20,true};
    ContinuousPlan checkpoint(bounds,20),withoutDiagnostics(bounds,20);int attempts=0;
    while(auto x=checkpoint.next()){
        check(withoutDiagnostics.next()==x,"reading diagnostic state must not change the next endpoint or binary probe");
        auto before=checkpoint.progress();check(before.pending==x&&!before.done,"debug snapshot identifies the currently pending trial");
        auto independent=before;independent.alive[0]=100;
        check(checkpoint.progress().alive[0]!=100,"debug snapshots cannot modify live binary-search brackets");
        bool alive=*x>=-5&&*x<=3.4;
        checkpoint.accept(alive);withoutDiagnostics.accept(alive);++attempts;
        auto after=checkpoint.progress();check(!after.pending,"completed probe is removed from the pending diagnostic slot");
        if(!before.endpoint){
            check(after.iterations==before.iterations+1,"debug iteration counts completed bisections independently for each side");
            check((alive?after.alive[before.side]:after.dead[before.side])==*x,"debug brackets retain the actual observed live/dead trial");
        }
    }
    check(!withoutDiagnostics.next()&&attempts==2+2*CbfBisectionSteps,"narrow CBF search ends after two endpoints and the configured bisections, without origin verification probes");
    check(checkpoint.progress().done&&checkpoint.window().width==withoutDiagnostics.window().width,"logging leaves the measured width unchanged");
    ContinuousPlan wide(bounds,20);wide.next();wide.accept(true);wide.next();
    check(wide.progress().wide&&wide.progress().done&&!wide.next(),"wide endpoint shortcut requires no extra origin witnesses");
    bool rejected=false;
    check(failureBeforeInput(false,3405,3421,3421),"death during the preceding cube jump is prefix failure, not a release-timing failure");
    check(failureBeforeInput(false,3405,3421,3521),"moving an unexecuted release by +100 does not reclassify an earlier prefix death");
    check(!failureBeforeInput(true,3405,3400,3400),"death after the current input has executed belongs to that trial");
    check(!failureBeforeInput(false,3405,3400,3410),"a late click dying after its original time is a legitimate late-offset failure");
    check(failureBeforeInput(false,3394,3400,3395)&&!failureBeforeInput(false,3395,3400,3395),"prefix classification uses the earlier source/trial time and excludes a boundary tie");

    // Exact event timestamps from Trip A #35 and Trip B #33. Their actual
    // release gaps are 24.68 and 21 frames, not the observed early-edge gap.
    Macro a;a.version=4;a.cbf=true;a.last=3000;a.inputs={event(2566,true),event(2591,false),event(2705,true)};
    a.inputs[0].fraction=.8897422361520504;a.inputs[1].fraction=.5673450584621946;a.inputs[2].fraction=.4816397064029432;
    Macro b;b.last=3000;b.inputs={event(2564,true),event(2585,false),event(2707,true)};
    for(auto const* macro:{&a,&b}){
        auto legal=intervals(*macro,20,true);check(legal[0].right==20,"both actual Trip clicks already have a complete +F20 domain");
        for(bool linked:{false,true})check(trialTimingLegal(*macro,0,-8.9,linked,true)&&trialTimingLegal(*macro,0,20,linked,true),"both original click-only and same-offset-release variants are legal through the actual Trip bounds");
        auto schedule=trialSchedule(*macro,0,0,30,false,true);
        auto find=[&](std::size_t index){return std::find_if(schedule.begin(),schedule.end(),[&](auto const& input){return input.index==index;})->time;};
        check(find(1)==find(0)&&find(2)==inputTime(macro->inputs[2],true),"Trip short-hold schedules pack crossed release at the click's timestamp");
    }
    double earlyA=inputTime(a.inputs[0])-5.009765625,lateA=inputTime(a.inputs[0])+3.408203125;
    double earlyB=2564-5.009765625,lateB=2564+6.298828125;
    check(std::abs(lateA-lateB)<.001&&earlyA-earlyB>2.88,"the saved Trip width difference is entirely the early edge; late edges coincide to .001 frame");

    Macro trip;trip.last=4000;trip.inputs={event(3400,true),event(3421,false),event(3532,true)};
    auto prefix=verifiedPrefixCenters({-1,0,3},1);
    check(prefix==std::vector<double>({-1,0,0}),"retain the verified prior click's -1 correction while measuring release; exclude unexecuted future corrections");
    auto schedule=trialSchedule(trip,0,1,0,false,true,prefix);
    check(schedule[0].time==3399&&schedule[1].time==3421&&schedule[2].time==3532,"Trip B release uses the same f3399 click that was actually verified, instead of silently reverting to f3400");

    Macro carried;carried.cbf=true;carried.version=4;carried.level="level";carried.last=100;
    carried.inputs={event(20,true),event(22,false),event(26,true)};
    carried.inputs[0].fraction=.25;carried.inputs[1].fraction=.125;carried.inputs[2].fraction=.875;
    Profile pending;pending.solverVersion=29;pending.hash="carried";pending.level="level";pending.config={10,true,true};pending.pathDistance=120;pending.results.resize(3);
    for(std::size_t i=0;i<3;++i)pending.results[i].index=i;
    pending.results[0].referenceOffset=2;pending.results[1].referenceOffset=1.125;
    auto stored=matjson::parse(encodeProfile(pending,carried).dump()).unwrap();auto loaded=decodeProfile(stored,carried,"carried");
    check(stored["verification-policy"].as<std::string>().unwrap()=="checkpoint trials; rebuild one checkpoint from macro origin on large drift or failed +0; no mandatory boundary audit","solver17 metadata records checkpoint recovery without claiming mandatory origin certification");
    auto legacy=pending;legacy.solverVersion=16;
    auto legacyJSON=matjson::parse(encodeProfile(legacy,carried).dump()).unwrap();
    check(decodeProfile(legacyJSON,carried,"carried").solverVersion==16&&legacyJSON["verification-policy"].as<std::string>().unwrap().find("edge brackets")!=std::string::npos,"historical origin-verified results retain their original policy and remain readable");
    auto wrongPolicy=stored;wrongPolicy["verification-policy"]=legacyJSON["verification-policy"];rejected=false;
    try{decodeProfile(wrongPolicy,carried,"carried");}catch(...){rejected=true;}check(rejected,"a new profile cannot incorrectly claim the retired full-origin protocol");
    check(loaded.results[0].referenceOffset==2&&loaded.results[1].referenceOffset==1.125,"a fractionally carried successor reference persists as a verified-baseline pending input");
    auto domain=referenceDomain(carried,1,true,29,{2,1.125,0});
    check(domain.left==1.125&&referenceBounds(domain,1.125,10).left==0,"release bounds use the effective preceding click and are relative to the carried release baseline");
    schedule=trialSchedule(carried,0,0,-.5,true,true,{2,0,0});
    check(schedule[0].time==21.75&&schedule[1].time==21.75,"relative linked-release probes keep both anchors at their requested time when the reference is packed");
    auto invalid=stored;invalid["pending-references"][1]["reference-offset"]=1.25;rejected=false;
    try{decodeProfile(invalid,carried,"carried");}catch(...){rejected=true;}check(rejected,"arbitrary fractional references cannot masquerade as a proved successor carry");
    invalid=stored;invalid["solver-version"]=15;rejected=false;
    try{decodeProfile(invalid,carried,"carried");}catch(...){rejected=true;}check(rejected,"historical solver files retain their integer-reference validation");
}
void legacyPair(){
    // Exact event shape from the reported 1-click / 1-release recording:
    // menu release at frame 0, followed by a falsely labelled hidden P2.
    Macro m;m.first=0;m.last=654;
    m.inputs={{0,false,false,1,0,105},{197,true,true,1,0,0},{267,false,true,1,0,0}};
    upgradeLegacyRecording(m);
    check(m.inputs.size()==2,"legacy menu release is not counted as an input");
    check(!m.inputs[0].player2&&!m.inputs[1].player2,"legacy hidden P2 routes back to the actual P1");
    check(!m.inputs[0].nativePlayer1&&!m.inputs[1].nativePlayer1,"legacy replay retains the original native routing bit");
    check(holdingBefore(m,257)[0][0]&&!holdingBefore(m,257)[1][0],"release checkpoint starts with the actual P1 holding");
    check(intervals(m,10)[1].effective,"release remains effective after migration");
    Recorder r;r.macro.first=0;r.macro.last=1;
    r.add(event(0,false));r.add(event(0,true));r.add(event(0,true));r.add(event(0,false));r.add(event(0,false));
    check(r.macro.inputs.size()==5,"new recording does not deduplicate genuine repeated clicks or releases");
    check(!holdingBefore(r.macro,1)[0][0],"same-frame genuine events retain their holding order");
    Macro realP2;realP2.first=0;realP2.last=100;realP2.inputs={{20,true,true,1,100,105}};
    upgradeLegacyRecording(realP2);check(realP2.inputs[0].player2,"migration does not remap a visible real P2");
}
void delayedCompletionRegression(){
    {
        // Captured PPF finale: the baseline enters its ending at30212,
        // before the virtual tail30453. Model a native animation action
        // surviving reset and changing the restored29956 prefix position.
        struct World {
            double x=42231.37890625;
            int pendingEndingActions=0;
            void nativeEnding(){++pendingEndingActions;}
            void restore(){x=42231.37890625;}
            void tickActions(){if(pendingEndingActions)x+=2.68359375;}
        } old;
        old.nativeEnding();old.restore();old.tickActions();
        check(old.x==42234.0625,"control model reproduces the captured post-ending prefix X change");
        for(auto mode:{"fast","cbf fast","accurate","optimize","alignment"}){
            (void)mode;World world;AttemptEvidence evidence;
            auto action=endAnimationAction(true,true,false);
            if(action==EndAnimationAction::Native)world.nativeEnding();
            else if(action==EndAnimationAction::CompleteTrial)evidence.completion=true;
            check(evidence.completion&&attemptOutcome(evidence,false,30212,30453)==true,"all measurement modes succeed before native ending actions start");
            world.restore();world.tickActions();
            check(world.x==42231.37890625&&world.pendingEndingActions==0,"checkpoint retries retain no ending action from the preceding baseline");
            evidence.collision=true;
            check(attemptOutcome(evidence,false,30212,30453)==false,"a collision later in the same ending-request tick still wins");
        }
        check(endAnimationAction(true,false,false)==EndAnimationAction::Discard,"a delayed ending request outside current trial physics cannot arm the next attempt");
        check(endAnimationAction(true,true,true)==EndAnimationAction::Native,"internal reset is not a successful measurement ending");
        check(endAnimationAction(false,true,false)==EndAnimationAction::Native&&endAnimationAction(false,false,false)==EndAnimationAction::Native,"Replay, recording and ordinary gameplay retain their native endings");
    }
    CompletionGate gate;gate.reset();
    check(!gate.accepts(true,false,false),"a late callback without a current native ending cannot complete a new attempt");
    gate.arm(true,false);
    check(gate.accepts(true,false,false),"actual native ending permits the Cocos completion callback outside the physics tick");
    AttemptEvidence evidence;evidence.completion=gate.accepts(true,false,false);
    check(attemptOutcome(evidence,false,30465,32865)==true,"delayed completion resolves validation without waiting for its ten-second timeout or another physics step");
    evidence.collision=true;
    check(attemptOutcome(evidence,false,30465,32865)==false,"a fatal contact still overrides delayed completion");
    auto oldAttempt=gate.attempt;gate.reset();
    check(gate.attempt!=oldAttempt&&!gate.accepts(true,false,false),"restoring a checkpoint invalidates the previous ending and its late callbacks");
    gate.arm(true,true);check(!gate.accepts(true,false,false),"native reset callbacks cannot arm an ending");
    check(gate.accepts(true,true,false),"instant completion directly inside current physics still works");
    gate.arm(true,false);
    check(!gate.accepts(false,false,false)&&!gate.accepts(true,true,true),"closed/stopped scenes and internal resets cannot accept a stale completion");
}
void attemptRegression(){
    check(!attemptOutcome({},false,188,654).has_value(),"an old completion flag cannot make a fresh attempt survive at its first tick");
    AttemptEvidence collision;collision.collision=true;collision.completion=true;
    check(attemptOutcome(collision,false,654,654)==false,"observed fatal contact wins over completion even if another mod cleared isDead");
    check(attemptOutcome({},true,200,654)==false,"actual player death remains fatal");
    AttemptEvidence completed;completed.completion=true;
    check(attemptOutcome(completed,false,650,654)==true,"actual completion callback is valid evidence");
    check(attemptOutcome({},false,654,654)==true,"alive at the survival horizon passes");

    Macro m;m.first=0;m.last=654;m.inputs={event(197,true),event(267,false)};
    auto bounds=intervals(m,10);
    // Oracle is a narrow 4-frame gate at each input, independent of animation
    // flags. Execute the actual production scheduler for each offset/variant.
    for(std::size_t target=0;target<2;++target){
        IntegerPlan plan(bounds[target],10,true);
        auto simulate=[&](int offset,bool linked){
            Frame start=m.inputs[target].frame-10;
            auto schedule=trialSchedule(m,start,target,offset,linked);
            auto eventTime=std::find_if(schedule.begin(),schedule.end(),[&](auto const& e){return e.index==target;});
            check(eventTime!=schedule.end()&&eventTime->time==m.inputs[target].frame+offset,"offset event really dispatches at the requested time, including -F at the checkpoint");
            auto other=std::find_if(schedule.begin(),schedule.end(),[&](auto const& e){return e.index==1;});
            if(target==0)check(other!=schedule.end()&&other->time==267+(linked?offset:0),"linked and unlinked release schedules are distinct");
            AttemptEvidence evidence;evidence.targetDispatched=true;evidence.collision=offset < -1||offset > 2;
            return attemptOutcome(evidence,false,654,654).value();
        };
        while(auto offset=plan.next()){
            bool alive=simulate(*offset,false);
            if(target==0&&!alive)alive=simulate(*offset,true);
            plan.accept(alive);
        }
        auto windows=segments(plan.outcomes,bounds[target],10);
        check(!plan.wide()&&windows.size()==1&&windows[0].width==4,"click/release 4f regression is measured as 4f, not >F");
    }
    m.inputs.push_back(event(267,true));
    auto sorted=trialSchedule(m,187,0,10,true);
    check(std::is_sorted(sorted.begin(),sorted.end(),[](auto const& a,auto const& b){return a.time<b.time;}),"shifted events are sorted chronologically");
    auto sameTime=trialSchedule(m,0);
    check(sameTime[1].index==1&&sameTime[2].index==2,"coincident release/click preserve their original order");
}
void revisionIsolation(){
    Config fast{10,true,false},cbf{10,true,true};
    auto original=profileFileName("same-macro",fast,"revision-A");
    auto edited=profileFileName("same-macro",fast,"revision-B");
    check(original!=edited,"editing the level creates a separate cache for the same macro");
    check(edited!=profileFileName("same-macro",cbf,"revision-B"),"fast and CBF caches stay separate within the edited revision");
    check(original!=profileFileName("other-macro",fast,"revision-A"),"different macros cannot share cached measurements");
    for(int old=3;old<SolverVersion;++old)check(original!=profileFileName("same-macro",fast,"revision-A",4,old),"new player-state solver never reuses older checkpoint result caches");
    check(original.ends_with("-solver32.fww.json"),"2.2091 physics results use a separate profile identity");
    check(profileRevisionMatches("revision-A","","revision-A"),"legacy solver3 profiles are retained for the original level");
    check(!profileRevisionMatches("revision-A","","revision-B"),"legacy profiles never become edited-level seeds");
    check(profileRevisionMatches("revision-A","revision-B","revision-B"),"a macro can be reused and measured on an edited level");
    check(!profileRevisionMatches("revision-A","revision-B","revision-A"),"edited-level results cannot replace original-level measurements");
    check(!profileRevisionMatches("revision-A","revision-B","revision-C"),"further edits invalidate only the matching revision cache");
    check(profileFileName(std::string(64,'a'),cbf,std::string(64,'b')).size()<140,"distance-qualified revision cache names retain Windows save-path headroom");
    check(!profileRevisionMatches("original",std::string(20,'a')+"revision-one",std::string(20,'a')+"revision-two"),"full revision validation rejects mismatches even if filename tags coincide");
}
void visualAndAudioFeedback(){
    using RGB=std::array<std::uint8_t,3>;
    check(windowStyle(1).color==RGB{255,48,48},"1f is red");
    check(windowStyle(2).color==RGB{255,196,0},"2f is orange");
    check(windowStyle(3).color==RGB{255,245,0},"3f is yellow");
    check(windowStyle(4).color==RGB{255,255,255},"4f is white");
    check(windowStyle(5).color==RGB{158,211,82}&&windowStyle(6).color==windowStyle(5).color,"5-6f is green");
    check(windowStyle(7).color==RGB{0,184,240}&&windowStyle(8).color==windowStyle(7).color,"7-8f is cyan");
    check(windowStyle(9).color==RGB{0,122,255}&&windowStyle(11).color==windowStyle(9).color,"9-11f is blue");
    check(windowStyle(11.49).color==windowStyle(11).color&&windowStyle(11.5).color==RGB{180,92,255},"CBF palette uses rounded integers at the 11/12 boundary");
    check(windowStyle(.499).color==RGB{255,40,150}&&windowStyle(.5).color==windowStyle(1).color,"CBF zero is pink and rounded one is red");
    check(windowStyle(3.499).pitch==windowStyle(3).pitch&&windowStyle(3.5).pitch==windowStyle(4).pitch,"CBF sound and color share integer rounding");
    check(windowStyle(5).pitch==1.&&windowStyle(6).pitch==1.,"5-6f preserves the uploaded sample's original pitch");
    double previous=0;
    for(double width:{1,2,3,4,5,7,9,12}){auto pitch=windowStyle(width).pitch;check(pitch>previous,"eight strictly increasing pitches");previous=pitch;}
    Measurement m;m.complete=true;
    m.windows={{-9,-7,3,false,false,false},{-1,4,6,false,false,true}};
    check(feedbackWidth(m)==6,"disjoint windows use the original window, not their sum or first segment");
    m.display="2+4*";check(feedbackWidth(m)==4,"visual overrides drive matching marker color and ding pitch");
    m.display="";m.windows[1].width=6.004;check(feedbackWidth(m)==6.004,"feedback retains raw CBF width until one integer rounding");
    m.windows[1].width=.499;check(windowStyle(*feedbackWidth(m)).color==RGB{255,40,150},"two-decimal formatting must not turn .499 into the red one bucket");
    m.ignored=true;check(!feedbackWidth(m),"unknown >F widths do not claim an exact audio tier");
    m.ignored=false;m.complete=false;check(!feedbackWidth(m),"unfinished inputs do not produce dings");
    Macro macro;macro.first=0;macro.last=400;macro.inputs={event(50,true),event(90,false),event(200,true)};
    auto later=trialSchedule(macro,90);
    check(later.size()==2&&later[0].index==1&&later[1].index==2,"checkpoint playback excludes past cues but includes an input at the restart frame");
}
void sceneLifecycle(){
    struct Session : SceneSession<int> {
        bool recording=false,running=false,replaying=false,pending=false;
        int saves=0,opens=0;
        void cleanup(){
            check(layer==nullptr,"scene access is revoked before cleanup can save or redraw");
            if(recording||running)++saves;
            recording=running=replaying=pending=false;
        }
        void enter(int* next,bool alive=true){
            bindScene(next,alive,[this]{cleanup();},[this](int* ready){
                check(layer==ready,"the new owner is published before ready callbacks");
                check(!recording&&!running&&!replaying&&!pending,"new scenes never inherit active tasks or deferred actions");
                ++opens;
            });
        }
        void exit(int* source){unbindScene(source,[this]{cleanup();});}
    } s;
    int levelA=1,levelB=2;
    s.enter(&levelA);auto first=s.sessionGeneration();
    s.recording=true;s.pending=true;
    s.enter(&levelA);
    check(s.sessionGeneration()==first&&s.recording&&s.pending&&s.opens==1,"repeated readiness checks preserve the current recording");
    s.enter(&levelB);
    check(s.layer==&levelB&&s.saves==1&&!s.recording&&!s.pending,"switching levels without an exit callback saves and clears the old recording");
    auto second=s.sessionGeneration();s.running=true;
    s.exit(&levelA);
    check(s.layer==&levelB&&s.running&&s.sessionGeneration()==second,"a late exit from the old scene cannot stop the new measurement");
    s.exit(&levelB);
    check(!s.layer&&!s.running&&s.saves==2,"quitting saves the measurement and leaves no active scene");
    s.enter(&levelB);
    check(s.layer==&levelB&&s.opens==3,"re-entering the edited level establishes a fresh usable session");
    auto third=s.sessionGeneration();s.replaying=true;s.pending=true;
    s.enter(&levelB,false);
    check(s.sessionGeneration()!=third&&!s.replaying&&!s.pending&&s.opens==4,"an expired owner at a reused address cannot retain an old task or generation");
    check(first!=second&&second!=third,"ticks from earlier scene generations cannot finish in their replacements");
    s.exit(&levelB);s.running=true;s.pending=true;
    s.enter(&levelA);
    check(!s.running&&!s.pending&&s.saves==3,"binding a new scene also clears orphaned task flags when there was no owner");
    s.exit(&levelA);
    for(int i=0;i<100;++i){s.enter(&levelA);s.exit(&levelA);s.enter(&levelB);s.exit(&levelA);check(s.layer==&levelB,"repeated late exits stay isolated");s.exit(&levelB);}
    check(!s.layer&&!s.recording&&!s.running&&!s.replaying&&!s.pending,"repeated edit/re-entry cycles end cleanly");
}
void pausedGameplay(){
    check(GameplayAvailability{true,true,false,true}.ready(),"paused gameplay stays available with Cocos running=false");
    check(GameplayAvailability{true,true,true,false}.ready(),"normal gameplay is available");
    check(!GameplayAvailability{true,true,false,false}.ready(),"an inactive unpaused scene is not available");
    check(!GameplayAvailability{false,true,true,true}.ready(),"background scenes cannot acquire ownership even if paused");
    check(!GameplayAvailability{true,false,false,true}.ready(),"a partially initialized scene is not ready merely because it is paused");
    struct Session : SceneSession<int> {
        bool task=false;int saves=0;
        void clean(){check(!layer,"real exit revokes scene access before cleanup");if(task)++saves;task=false;}
        void ready(int* p,GameplayAvailability state){if(state.ready())bindScene(p,true,[this]{clean();},[](int*){});}
        void onExit(int* p,bool active,bool paused){sceneExit(p,active,paused,[this]{clean();});}
        void quit(int* p){unbindScene(p,[this]{clean();});}
    } s;
    int a=1,b=2;
    for(int mode=0;mode<3;++mode){
        s.ready(&a,{true,true,true,false});auto generation=s.sessionGeneration();s.task=true;
        s.onExit(&a,true,true); // native pauseGame calls onExit after isPaused=true
        s.ready(&a,{true,true,false,true}); // scheduler, panel open, Record/Run
        check(s.layer==&a&&s.task&&s.sessionGeneration()==generation,"pausing preserves recording/replay/measurement and the panel's scene generation");
        s.ready(&a,{true,true,true,false});
        check(s.task&&s.sessionGeneration()==generation,"resuming never reinitializes the macro or current task");
        s.quit(&a);check(!s.layer&&!s.task,"Quit still closes a paused or running session");
    }
    check(s.saves==3,"only real quits save and close the three tasks");
    s.ready(&a,{true,true,false,true});auto pausedEntry=s.sessionGeneration();
    check(s.layer==&a,"opening FW can first acquire a level while already paused");
    s.task=true;s.ready(&a,{true,true,true,false});
    check(s.task&&s.sessionGeneration()==pausedEntry,"a task started in the pause panel survives the panel's Resume action");
    s.ready(&b,{true,true,true,false});auto replacement=s.sessionGeneration();s.task=true;
    s.onExit(&a,true,true);s.onExit(&a,false,false);
    check(s.layer==&b&&s.task&&s.sessionGeneration()==replacement,"late exit callbacks from an earlier scene cannot stop the replacement");
    s.onExit(&b,true,false);
    check(!s.layer&&!s.task,"a genuine non-pause onExit retains the original safe cleanup behavior");
    s.ready(&a,{true,true,false,true});s.task=true;s.onExit(&a,false,true);
    check(!s.layer&&!s.task,"a paused scene that no longer owns GD's active layer is cleaned up");
}
void accurateAlgorithm(){
    auto calc=accurateCalc({0,1,3,3,0},2);
    check(calc.f1==2&&calc.f2==3&&calc.left==0&&calc.right==1,"calc chooses the interval minimizing inverse widths");
    check(accurateCalc({0,0,0},1).f1==0,"all-dead R has no finite objective and returns zero widths");
    check(accurateCalc({3,3,3},1).f1==3&&accurateCalc({3,3,3},1).f2==3,"fully live R gives infinite sentinel widths");
    auto largest=accurateCalc(std::vector<int>(241,241),120);
    check(largest.f1==241&&largest.f2==241&&largest.left==-120&&largest.right==120,"the largest supported F uses exact objective arithmetic");
    // Enumerate all small R arrays and compare against a separate floating
    // point oracle; the production comparison itself uses exact integers.
    for(int code=0;code<1024;++code){
        int n=code;std::vector<int> r(5);for(int& v:r){v=n%4;n/=4;}
        auto best=accurateCalc(r,2);double objective=1e100;
        for(int l=0;l<5;++l)for(int h=l;h<5;++h){
            int count=*std::min_element(r.begin()+l,r.begin()+h+1);
            if(count)objective=std::min(objective,1./(h-l+1)+1./count);
        }
        if(objective==1e100)check(best.f1==0&&best.f2==0,"zero rows cannot divide by zero");
        else check(std::abs(1./best.f1+1./best.f2-objective)<1e-12,"calc matches the exhaustive independent objective oracle");
    }
    // Compare the adaptive SWA search with an independent full-grid oracle.
    Bounds bx{-1,2,-1,2,true},by{-2,1,-2,1,true};AccuratePlan plan(bx,by,3);
    std::vector<int> expected(7);int trials=0;
    for(int x=-1;x<=2;++x)for(int y=-2;y<=1;++y)if(std::abs(x+y)<=1)++expected[x+3];
    std::set<std::pair<int,int>> tested;
    while(auto trial=plan.next()){
        check(plan.next()==trial,"polling accurate plan never consumes a trial twice");
        auto [x,y]=*trial;check(x>=-1&&x<=2&&y>=-2&&y<=1,"accurate trials honor original midpoint and level bounds");
        check(tested.insert(*trial).second,"conditional rows reuse search probes without duplicate attempts");
        plan.accept(std::abs(x+y)<=1);++trials;
    }
    check(trials<=16&&plan.r==expected,"adaptive SWA counts match exhaustive connected-window counts");
    check(plan.r[0]==0&&plan.r[1]==0&&plan.r[6]==0,"R retains 2F+1 entries with illegal x set to zero");
    AccuratePlan terminal(bx,{},3);int terminalTrials=0;
    while(auto trial=terminal.next()){terminal.accept(trial->first>=0);++terminalTrials;}
    check(terminalTrials==4&&terminal.r==std::vector<int>({0,0,0,7,7,7,0}),"virtual c2 contributes 2F+1 equivalent y values to each surviving x");
    Macro macro;macro.first=0;macro.last=200;macro.inputs={event(20,true),event(50,false),event(80,true),event(110,false)};
    auto bounds=intervals(macro,3);std::vector<Measurement> seed(4);
    for(int i=0;i<4;++i){seed[i].index=i;seed[i].complete=true;seed[i].windows={{-1,1,3,false,false,true}};}
    seed[1].windows={{-2,2,5,false,false,true}};seed[1].display="1";
    seed[2].windows={{-2,2,5,false,false,true}};
    auto pairs=accuratePairs(macro,bounds,seed,3,0);
    check(pairs.size()==2&&pairs[0].first==0&&pairs[0].second==3&&!pairs[0].third,"filter skips consecutive >F inputs but retains width equal to F");
    check(pairs[0].until==200&&!pairs[1].second,"missing successors use a virtual input and the recording end");
    auto schedule=pairSchedule(macro,17,pairs[0],-1,2);
    check(schedule.size()==4&&schedule[0].time==19&&schedule[1].time==50&&schedule[2].time==80&&schedule[3].time==112,"only c1 and c2 move; filtered events and corresponding releases stay on the macro");
    check(macro.inputs.size()==4,"filtering never deletes playback events");
    auto middle=accuratePairs(macro,bounds,seed,3,100);
    check(middle.size()==1&&middle[0].first==3,"accurate can start mid-level without scheduling a checkpoint in the past");
    seed[3].complete=false;bool rejected=false;
    try{(void)accuratePairs(macro,bounds,seed,3,0);}catch(std::invalid_argument const&){rejected=true;}
    check(rejected,"an unmeasured input is never silently filtered as >F");
    std::vector<Measurement> scores(4);for(auto& m:scores){m.complete=true;m.accurateWidth=7;}
    applyPairWidths(scores,PairMeasurement{{0,1,2,80},{},AccurateCalc{3,5}},3);
    applyPairWidths(scores,PairMeasurement{{1,2,3,110},{},AccurateCalc{2,4}},3);
    check(scores[0].accurateWidth==3&&scores[1].accurateWidth==2&&scores[2].accurateWidth==4&&scores[3].accurateWidth==7,"overlapping pairs take minima; untouched inputs keep 2F+1");
    check(format(scores[1],false)=="2"&&feedbackWidth(scores[1])==2,"accurate values drive labels, colors and Replay pitches");
    scores[1].display="9";check(feedbackWidth(scores[1])==9&&scores[1].accurateWidth==2,"display overrides never modify accurate measurements");
    check(Config{3,true,true,true}.key()=="accurate-F3"&&Config{3,false,false,true}.mode()=="accurate","accurate has an independent cache identity");
    Macro ties;ties.first=0;ties.last=100;ties.inputs={event(20,true),event(20,false),event(30,true)};
    auto tied=pairSchedule(ties,0,InputPair{0,1,2,30},0,0);
    check(tied[0].index==0&&tied[1].index==1,"pair schedules preserve original same-frame order");
}
void recordingAutosave(){
    SaveCadence cadence;cadence.reset(10);
    for(int tick=0;tick<120;++tick)check(!cadence.due(10+tick/240.),"per-tick event overwrites do not trigger disk snapshots before wall-time deadline");
    check(cadence.due(10.5)&&!cadence.due(10.5),"one snapshot per deadline, including immediately repeated callbacks");
    check(cadence.due(30)&&!cadence.due(30.01),"time spent respawning does not build a burst of catch-up saves");
    std::promise<void> began,release;auto unlocked=release.get_future().share();
    std::vector<int> writes;
    {
        AsyncSave<int> saver([&](int const& snapshot){
            if(snapshot==1){began.set_value();unlocked.wait();}
            writes.push_back(snapshot);return std::string{};
        });
        saver.submit(1);began.get_future().wait();
        // The writer is deliberately blocked: these must not wait for it.
        saver.submit(2);saver.submit(3);saver.submit(4);
        release.set_value();
        check(saver.flush(5).empty(),"stop waits for the final snapshot and reports success");
        check(writes.front()==1&&writes.back()==5&&std::find(writes.begin(),writes.end(),2)==writes.end()&&std::find(writes.begin(),writes.end(),3)==writes.end(),"slow writer coalesces obsolete snapshots and cannot overwrite the final recording later");
    }
    AsyncSave<int> failure([](int const&){throw std::runtime_error("disk unavailable");return std::string{};});
    check(failure.flush(1)=="disk unavailable"&&failure.error()=="disk unavailable","worker exceptions are returned to gameplay instead of silently losing recording data or terminating");
    std::string saved;
    AsyncSave<Macro> native([&](Macro const& m){saved=encodeMacro(m).dump();return std::string{};});
    Recorder recorder;recorder.macro.first=0;recorder.macro.last=101;
    recorder.add(event(10,true));recorder.add(event(20,false));native.submit(recorder.macro);
    recorder.rewind();recorder.enter(10);recorder.add(event(11,true));
    recorder.enter(20);auto e=event(21,false);e.phase=InputPhase::Queue;e.reference=InputReference{21./240.,2.123456789012345};recorder.add(e);
    recorder.finish(30,true);check(native.flush(recorder.macro).empty(),"final practice-overwrite snapshot reaches the native codec");
    auto restored=decodeMacro(matjson::parse(saved).unwrap());
    check(restored.inputs.size()==2&&restored.inputs[0].frame==11&&restored.inputs[1].frame==21&&restored.inputs[1].phase==InputPhase::Queue&&restored.inputs[1].reference==e.reference&&restored.finished,"coalesced saves preserve exact phases/reference precision and remove overwritten practice events");
}
void exactPlayerCheckpoint(){
    struct Scalars {
#define FWC_TEST_FIELD(name) double name{};
        FWC_TRIAL_MOTION_FIELDS(FWC_TEST_FIELD)
#undef FWC_TEST_FIELD
    };
    struct Point {float x=0,y=0;bool operator==(Point const&) const=default;};
    struct Player:Scalars {
        Point node{17,91.5f},m_position{17,91.25f};
        float rx=23.75f,ry=23.125f,sx=-.75f,sy=.75f,kx=2.25f,ky=-1.125f;
        bool m_isObjectRectDirty=false,m_isOrientedBoxDirty=false;
        Point const& getPosition(){return node;}
        float getRotationX(){return rx;}float getRotationY(){return ry;}
        float getScaleX(){return sx;}float getScaleY(){return sy;}
        float getSkewX(){return kx;}float getSkewY(){return ky;}
        void setPosition(Point p){node=p;m_position=p;}
        void setRotation(float r){rx=ry=r;m_rotationSpeed=0;}
        void setRotationY(float r){ry=r;}
        void setScaleX(float s){sx=s;}void setScaleY(float s){sy=s;}
        void setSkewX(float s){kx=s;}void setSkewY(float s){ky=s;}
    } original;
    original.m_yVelocity=6.123456789012345;original.m_rotationSpeed=37.125;
    original.m_rotateSpeed=12.875;original.m_isRotating=1;original.m_slopeRotation=.123456789012345;
    original.m_stateForce=4;original.m_stateBoostY=7;original.m_stateBoostX=1;
    original.m_holdingButtons=1;original.m_wasJumpBuffered=0;original.m_isDashing=1;
    TrialMotion<Player> fields;fields.capture(&original);
    TrialPose<Player> pose;pose.capture(&original);
    auto advance=[](Player& p){
        // A rotation-dependent collision model: this is a portable regression
        // for preserving state, not a replacement implementation of GD physics.
        p.node.y+=float(std::sin(p.rx*3.141592653589793/180.)*.2+p.m_yVelocity/240.+p.m_slopeRotation*.01);
        p.rx+=float(p.m_rotationSpeed/240.);p.m_position=p.node;
    };
    auto expected=original;advance(expected);
    for(int attempt=0;attempt<5;++attempt){
        auto player=original;
        player.rx=player.ry=0;player.m_rotationSpeed=0;player.m_isRotating=0;
        player.m_yVelocity=6.123;player.m_position={0,0};player.node.y+=.125f;
        auto vanilla=player;advance(vanilla);
        check(vanilla.node!=expected.node,"native-style pose reset changes a rotation-dependent continuation even with the same inputs");
        pose.restore(&player);fields.restore(&player);
        check(player.node==original.node&&player.m_position==original.m_position,"restore preserves distinct Cocos and internal physics positions rather than flattening their caches");
        check(player.rx==original.rx&&player.ry==original.ry&&player.sx==original.sx&&player.sy==original.sy&&player.kx==original.kx&&player.ky==original.ky,"restore preserves asymmetric rotation, signed scale and skew");
        check(player.m_rotationSpeed==37.125&&player.m_rotateSpeed==12.875&&player.m_isRotating==1&&player.m_stateForce==4&&player.m_stateBoostY==7&&player.m_stateBoostX==1,"native setter/reset side effects cannot erase the saved angular velocity or force/boost state");
        check(player.m_holdingButtons==1&&player.m_wasJumpBuffered==0&&player.m_isDashing==1,"full pose rewind retains dash and held channels without manufacturing a consumed buffer");
        check(player.m_isObjectRectDirty&&player.m_isOrientedBoxDirty,"restoring rotation invalidates cached collision rectangles and oriented boxes");
        advance(player);check(player.node==expected.node&&player.rx==expected.rx&&player.m_yVelocity==expected.m_yVelocity,"independent repeated trials resume the original continuation with exact saved velocity");
    }
    struct Ring {int refs=0;Ring()=default;Ring(Ring const&)=delete;} first,second;
    struct Reference {
        Ring* p;
        explicit Reference(Ring* value):p(value){++p->refs;}
        Reference(Reference const& other):Reference(other.p){}
        Reference(Reference&& other) noexcept:p(std::exchange(other.p,nullptr)){}
        ~Reference(){if(p)--p->refs;}
        Ring* data() const{return p;}
    };
    struct Array {
        std::vector<Ring*> entries;
        unsigned count(){return entries.size();}
        Ring* objectAtIndex(unsigned i){return entries.at(i);}
        void addObject(Ring* p){entries.push_back(p);++p->refs;}
        void removeAllObjects(){for(auto* p:entries)--p->refs;entries.clear();}
        ~Array(){removeAllObjects();}
    } live;
    live.addObject(&first);live.addObject(&second);
    {
        TrialArray<Reference> saved;saved.capture(&live);
        live.removeAllObjects();live.addObject(&second);
        check(first.refs==1,"saved touching-ring contents retain non-copyable nodes after a later trial clears the live array");
        for(int attempt=0;attempt<3;++attempt){
            saved.restore(&live);
            check(live.entries==std::vector<Ring*>{&first,&second},"every restore preserves the original touching-ring order and identities");
            live.removeAllObjects();
        }
    }
    check(first.refs==0&&second.refs==0,"releasing the checkpoint drops retained ring references without leaks");
}
void extendedTrialIsolation(){
    struct Scalars {
#define FWC_TEST_SCALAR(name) double name{};
        FWC_TRIAL_MOTION_FIELDS(FWC_TEST_SCALAR)
#undef FWC_TEST_SCALAR
    };
    struct Player:Scalars {
        std::unordered_set<int> m_usedRings;
        std::unordered_map<int,double> m_rotateObjectsRelated;
        std::unordered_map<int,void*> m_potentialSlopeMap;
    } player;
    player.m_lastJumpTime=81;player.m_lastLandTime=80.9;player.m_totalTime=81.3;
    player.m_platformRideTime=1./240.;player.m_usedRings={4};player.m_rotateObjectsRelated={{7,.123456789012345}};
    TrialMotion<Player> checkpoint;checkpoint.capture(&player);
    auto canJump=[&]{return 81.4-player.m_lastJumpTime>.1;};
    player.m_lastJumpTime=84.6;player.m_lastLandTime=84.7;player.m_totalTime=85;
    player.m_usedRings.insert(9);player.m_rotateObjectsRelated[7]=99;player.m_potentialSlopeMap[20]=&player;
    check(!canJump(),"a previous trial's future jump clock can suppress the identical next attempt");
    checkpoint.restore(&player);
    check(canJump()&&player.m_lastLandTime==80.9&&player.m_totalTime==81.3&&player.m_platformRideTime==1./240.,"trial rewind restores exact original physics clocks, independent of native respawn defaults");
    check(player.m_usedRings==std::unordered_set<int>{4}&&player.m_rotateObjectsRelated[7]==.123456789012345&&player.m_potentialSlopeMap.empty(),"ring and slope/rotation caches are deep snapshots, with no later-trial entries");
}
void checkpointDashRegression(){
    struct Checkpoint {bool m_jumpBuffered=true,m_isDashing=true;int refs=0;} p1,p2;
    struct Reference {
        Checkpoint* pointer;
        explicit Reference(Checkpoint* p):pointer(p){++pointer->refs;}
        Reference(Reference const& other):Reference(other.pointer){}
        Reference(Reference&& other) noexcept:pointer(std::exchange(other.pointer,nullptr)){}
        ~Reference(){if(pointer)--pointer->refs;}
        Checkpoint* data() const{return pointer;}
    };
    struct Player {
        bool m_isDashing=true;
        double m_dashX=.8,m_dashY=.6,m_dashAngle=37,m_dashStartTime=60.85;
        void* m_dashRing=nullptr;
        int m_dashFireFrame=14601;
        bool nativeDashInitialized=false;
    } player;
    player.m_dashRing=&p1;
    auto const saved=player;
    auto restoreDemoState=[&]{
        auto initialized=player.nativeDashInitialized;
        player=saved;
        player.nativeDashInitialized=initialized;
    };
    auto nativeLoad=[&](Checkpoint const& cp){
        player.m_isDashing=false;player.nativeDashInitialized=false;
        // Native PlayerObject::loadFromCheckpoint gates startDashing on BOTH
        // bits, after PlayLayer has overwritten jump from physical UI keys.
        if(cp.m_jumpBuffered&&cp.m_isDashing){
            player.m_isDashing=true;player.nativeDashInitialized=true;
            player.m_dashStartTime=99;player.m_dashX=0;player.m_dashY=0;
            player.m_dashAngle=0;player.m_dashRing=nullptr;player.m_dashFireFrame=0;
        }
    };
    {
        CheckpointInputGuard<Reference,Checkpoint> guard(true,&p1,&p2);
        p1.m_jumpBuffered=false;nativeLoad(p1);restoreDemoState();
        check(!player.nativeDashInitialized,"restoring Holding/dash only after native load misses the dash initializer");
    }
    for(int trial=0;trial<6;++trial){
        {
            CheckpointInputGuard<Reference,Checkpoint> guard(true,&p1,&p2);
            check(p1.refs==1&&p2.refs==1,"both saved player checkpoints stay retained through native callbacks");
            p1.m_jumpBuffered=false;p2.m_jumpBuffered=false; // physical keys are up
            primeCheckpointInput(&p1,false,saved.m_isDashing,true); // consumed orb buffer, logical Holding
            nativeLoad(p1);
            check(player.nativeDashInitialized,"priming immediately before player load resumes dash even with consumed jump buffer");
            restoreDemoState();
            check(player.m_isDashing&&player.m_dashX==.8&&player.m_dashY==.6&&player.m_dashAngle==37&&player.m_dashStartTime==60.85&&player.m_dashRing==&p1&&player.m_dashFireFrame==14601,"dash rewind retains original vector, clock, ring and fire frame");
            primeCheckpointInput(&p2,true,false,false);
            check(p2.m_jumpBuffered,"P2 restores its independently saved jump buffer");
        }
        check(p1.m_jumpBuffered&&p2.m_jumpBuffered&&p1.refs==0&&p2.refs==0,"each trial restores checkpoint flags and releases temporary references");
    }
    p1.m_jumpBuffered=false;
    {
        CheckpointInputGuard<Reference,Checkpoint> guard(true,&p1,nullptr);
        primeCheckpointInput(&p1,false,true,true);nativeLoad(p1);
        check(player.nativeDashInitialized,"previously cleared checkpoint bit does not prevent anchor-held dash recovery");
    }
    check(!p1.m_jumpBuffered,"checkpoint guard preserves the actual original bit, not a hardcoded hold");
    primeCheckpointInput(&p1,false,true,false);
    check(!p1.m_jumpBuffered,"released input is not manufactured into Holding");
    primeCheckpointInput(&p1,false,false,true);
    check(!p1.m_jumpBuffered,"ordinary held input does not recreate a consumed orb buffer");
    {
        CheckpointInputGuard<Reference,Checkpoint> guard(false,&p1,&p2);
        check(p1.refs==0&&p2.refs==0,"normal user resets retain no controlled-checkpoint state");
        p1.m_jumpBuffered=true;p2.m_jumpBuffered=false;
    }
    check(p1.m_jumpBuffered&&!p2.m_jumpBuffered,"normal user resets keep native UI-based checkpoint changes");
    primeCheckpointInput<Checkpoint>(nullptr,true,true,true);
}
void boundedCheckpointLifecycle(){
    struct Marker {
        int* scene=nullptr;bool registered=false,active=false;int activations=0,removals=0;
        void activateObject(){check(registered,"checkpoint marker must be registered before native activation");active=true;++activations;}
        void detach(){check(registered&&active,"native deletion sees a complete marker lifecycle");registered=active=false;--*scene;++removals;}
    };
    struct Checkpoint {
        Marker marker;Marker* m_physicalCheckpointObject=&marker;
        int refs=0,id=0;double savedAngle=0;bool savedHolding=false;
        Checkpoint()=default;Checkpoint(Checkpoint const&)=delete;
    };
    struct Reference {
        Checkpoint* pointer;
        explicit Reference(Checkpoint* p):pointer(p){++pointer->refs;}
        Reference(Reference const& other):Reference(other.pointer){}
        Reference(Reference&& other) noexcept:pointer(std::exchange(other.pointer,nullptr)){}
        ~Reference(){if(pointer)--pointer->refs;}
        Checkpoint* data() const{return pointer;}
    };
    struct Array {
        std::vector<Checkpoint*> points;
        unsigned count() const{return points.size();}
        Checkpoint* objectAtIndex(unsigned i){return points.at(i);}
        bool containsObject(Checkpoint* p){return std::find(points.begin(),points.end(),p)!=points.end();}
        void addObject(Checkpoint* p){points.push_back(p);++p->refs;}
        void removeAllObjects(){for(auto* p:points)--p->refs;points.clear();}
        ~Array(){removeAllObjects();}
    } stack;
    struct Layer {
        Array* m_checkpointArray;Checkpoint* m_currentCheckpoint;
        int sceneMarkers=0,removals=0;bool veto=false,alive=true,exitOnRemove=false;
        Checkpoint* addDuringRemoval=nullptr;
        void storeCheckpoint(Checkpoint* point){
            m_checkpointArray->addObject(point);point->marker.scene=&sceneMarkers;
            point->marker.registered=true;++sceneMarkers;
        }
        void removeCheckpoint(bool first){
            check(first,"bounded checkpoint eviction uses the native first-point removal path");
            if(veto)return;
            auto* point=m_checkpointArray->objectAtIndex(0);point->marker.detach();
            --point->refs;m_checkpointArray->points.erase(m_checkpointArray->points.begin());++removals;
            if(auto* extra=std::exchange(addDuringRemoval,nullptr))storePracticeCheckpoint(this,extra);
            if(exitOnRemove)alive=false;
        }
    } layer{&stack,nullptr};
    static_assert(CheckpointLimit==50);
    std::array<Checkpoint,66> points;Checkpoint startPos;layer.m_currentCheckpoint=&startPos;
    std::set<int> cached;
    auto removed=[&](Checkpoint* p){check(p->refs>0,"evicted checkpoint stays retained until its cache is erased");cached.erase(p->id);};
    for(int i=0;i<65;++i){
        auto& point=points[i];point.id=i;point.savedAngle=17.125+i;point.savedHolding=i%2==0;
        bool ok=trimCheckpointStack<Reference>(&layer,CheckpointLimit-1,[&](Checkpoint* p){return p==&points[0];},removed,[&]{return layer.alive;});
        check(ok&&stack.count()<CheckpointLimit,"reserve a slot before native store can evict the pinned origin");
        storePracticeCheckpoint(&layer,&point);cached.insert(i);
        check(stack.count()<=CheckpointLimit&&layer.sceneMarkers==int(stack.count())&&cached.size()==stack.count(),"custom points stay bounded with no orphaned markers or snapshots");
        check(stack.containsObject(&points[0])&&stack.containsObject(&point),"accurate/optimize origin and current trial anchors cannot be evicted");
        check(point.savedAngle==17.125+i&&point.savedHolding==(i%2==0),"V checkpoints retain the actual custom player pose and Holding");
    }
    std::vector<Checkpoint*> retained{&points[0]};
    for(int i=16;i<65;++i)retained.push_back(&points[i]);
    check(layer.removals==15&&stack.points==retained,"oldest unpinned points are removed through native cleanup while retained points keep their order");
    check(layer.m_currentCheckpoint==&startPos,"bounded practice eviction never overwrites or frees the separate native StartPos checkpoint");
    for(int i=1;i<16;++i)check(points[i].refs==0&&!points[i].marker.registered&&points[i].marker.removals==1,"eviction releases old point references and detaches each marker exactly once");
    auto original=stack.points;auto oldCached=cached;
    layer.veto=true;
    check(!trimCheckpointStack<Reference>(&layer,49,[&](Checkpoint* p){return p==&points[0];},removed,[&]{return layer.alive;})&&stack.points==original&&cached==oldCached&&layer.sceneMarkers==50,"native deletion veto restores reference order without erasing snapshots or detaching markers itself");
    layer.veto=false;
    check(!trimCheckpointStack<Reference>(&layer,49,[](Checkpoint*){return true;},removed,[&]{return layer.alive;})&&stack.points==original,"a fully pinned stack fails safely without deleting a live anchor or spinning");
    points[65].id=65;layer.addDuringRemoval=&points[65];
    check(!trimCheckpointStack<Reference>(&layer,49,[&](Checkpoint* p){return p==&points[0];},removed,[&]{return layer.alive;})&&stack.containsObject(&points[65])&&points[65].marker.active,"unexpected native additions are preserved instead of discarding their live markers through a stale array rebuild");
    layer.exitOnRemove=true;
    auto before=stack.count();
    check(!trimCheckpointStack<Reference>(&layer,49,[](Checkpoint*){return false;},removed,[&]{return layer.alive;})&&stack.count()==before-1,"scene replacement during removal does not resurrect checkpoints into the departed scene");
    layer.exitOnRemove=false;
    while(stack.count())layer.removeCheckpoint(true);
    check(layer.sceneMarkers==0,"native cleanup leaves no retained scene marker after all checkpoints are gone");
    for(auto const& point:points)check(point.refs==0,"all temporary pruning references are balanced");
}
void checkpointOrderRegression(){
    struct Marker {int activations=0;void activateObject(){++activations;}} marker;
    struct Checkpoint {
        Marker* m_physicalCheckpointObject=nullptr;
        int refs=0;
        Checkpoint()=default;
        Checkpoint(Checkpoint const&)=delete;
        Checkpoint* copy()=delete; // The real checkpoint's copy returns null.
    } a,b,c;
    struct Reference {
        Checkpoint* pointer;
        explicit Reference(Checkpoint* p):pointer(p){++pointer->refs;}
        Reference(Reference const& other):Reference(other.pointer){}
        Reference(Reference&& other) noexcept:pointer(std::exchange(other.pointer,nullptr)){}
        ~Reference(){if(pointer)--pointer->refs;}
        Checkpoint* data() const{return pointer;}
    };
    struct Stack {
        std::vector<Checkpoint*> objects;
        unsigned count() const{return objects.size();}
        Checkpoint* objectAtIndex(unsigned i){return objects.at(i);}
        bool containsObject(Checkpoint* p){return std::find(objects.begin(),objects.end(),p)!=objects.end();}
        void addObject(Checkpoint* p){objects.push_back(p);++p->refs;}
        void removeAllObjects(){for(auto* p:objects)if(p)--p->refs;objects.clear();}
        ~Stack(){removeAllObjects();}
    } stack;
    stack.addObject(&a);stack.addObject(&b);stack.addObject(&c);
    auto original=retainCheckpointOrder<Reference>(&stack);
    check(original&&a.refs==2&&b.refs==2&&c.refs==2,"checkpoint snapshot retains original non-copyable objects");
    stack.removeAllObjects();
    check(a.refs==1&&b.refs==1&&c.refs==1,"native checkpoints remain alive while the native stack is reordered");
    stack.addObject(&b);stack.addObject(&c);stack.addObject(&a);
    restoreCheckpointOrder(&stack,*original);
    check(stack.objects==std::vector<Checkpoint*>({&a,&b,&c}),"restore preserves exact native checkpoint identities and original order");
    original.reset();check(a.refs==1&&b.refs==1&&c.refs==1,"temporary references are released without deleting stack-owned checkpoints");
    stack.objects.push_back(nullptr);
    auto invalid=retainCheckpointOrder<Reference>(&stack);
    check(!invalid&&a.refs==1&&b.refs==1&&c.refs==1,"a malformed stack is rejected without retaining null or leaking prior entries");
    check(checkpointToLoad(true,true,&a,&c)==&a,"internal rewind explicitly loads its entry even if another checkpoint was selected");
    check(checkpointToLoad(false,true,&a,&c)==&c,"ordinary player resets keep their selected checkpoint");
    check(checkpointToLoad(true,false,&a,&c)==&c,"another gameplay scene cannot inherit the analyzer checkpoint");
    stack.removeAllObjects();
    struct Layer {
        Stack* m_checkpointArray;
        Checkpoint* m_currentCheckpoint;
        void storeCheckpoint(Checkpoint* p){m_checkpointArray->addObject(p);}
    } layer{&stack,&a};
    ++a.refs; // GD owns its native StartPos snapshot independently.
    b.m_physicalCheckpointObject=&marker;storePracticeCheckpoint(&layer,&b);
    check(marker.activations==1,"measurement placement performs the native markCheckpoint activation after storing its physical marker");
    check(layer.m_currentCheckpoint==&a&&b.refs==1,"creating measurement checkpoints never aliases the native StartPos snapshot");
    stack.removeAllObjects();
    check(layer.m_currentCheckpoint==&a&&a.refs==1&&b.refs==0,"deleting all measurement checkpoints leaves the native reset snapshot valid");
    --a.refs;
}
void accurateFastDomains(){
    // The submitted 9-input recording and its saved fast/multi window widths.
    Macro macro;macro.first=0;macro.last=643;
    macro.inputs={event(125,false),event(197,true),event(267,false),event(440,true),event(506,false),event(548,true),event(570,false),event(589,true),event(640,false)};
    auto bounds=intervals(macro,10,false,29);std::vector<Measurement> seed(9);
    const std::array<std::pair<int,int>,8> edges{{{-1,2},{-1,1},{-10,9},{-1,4},{-2,2},{-3,2},{-2,1},{-10,2}}};
    for(std::size_t i=1;i<9;++i){
        auto& s=seed[i];s.index=i;s.complete=true;auto [l,r]=edges[i-1];s.windows={{double(l),double(r),double(r-l+1),l==-10,r==10,true}};
        s.outcomes.assign(21,Dead);
        for(int f=-10;f<=10;++f)s.outcomes[f+10]=f<bounds[i].lo||f>bounds[i].hi?Outside:f>=l&&f<=r?Alive:Dead;
    }
    auto pairs=accuratePairs(macro,bounds,seed,10,41);
    check(pairs.size()==6&&pairs[1].first==2&&pairs[1].second==4&&pairs[1].third==5,"reported 9-input fixture filters the 20f and 13f inputs before pairing");
    int trials=0;std::vector<int> observed(21);
    auto xMask=accurateDomain(seed[1],bounds[1],10),yMask=accurateDomain(seed[2],bounds[2],10);
    AccuratePlan plan(bounds[1],bounds[2],10,xMask);
    while(auto trial=plan.next()){
        auto [x,y]=*trial;check(x>=-1&&x<=2&&y>=bounds[2].lo&&y<=bounds[2].hi,"x uses its fast mask while y uses the whole legal measurement interval");
        bool survivesPair=x!=1&&y>=x&&y<=x+2; // The conditional window moves.
        plan.accept(survivesPair);++trials;
    }
    observed[9]=observed[10]=observed[12]=3;
    check(trials<84&&plan.r==observed,"adaptive rows retain their full shifted width without scanning all 441 cells");
    check(plan.rows.back().anchor==2&&plan.rows.back().right==4&&plan.rows.back().outcomes[14]==Alive,"c2 can survive outside its independent fast mask");
    check(plan.r[9]==3&&plan.r[10]==3&&plan.r[11]==0&&plan.r[12]==3,"a zero inside the fast window is measured and preserved");
    auto result=accurateCalc(plan.r,10);
    check(result.left==-1&&result.right==0&&result.f1==2&&result.f2==3,"calc treats intervals crossing internal R=0 as infinite cost");
    seed[1].display="21";check(accurateDomain(seed[1],bounds[1],10)==xMask,"display overrides cannot expand the fast measurement domain");
    auto multi=seed[1];multi.windows.push_back({6,7,2,false,false,false});multi.outcomes[16]=Alive;multi.outcomes[17]=InferredAlive;
    auto disconnected=accurateDomain(multi,bounds[1],10);
    check(disconnected[16]==1&&disconnected[17]==1&&disconnected[15]==0,"disconnected surviving windows are retained without filling their gaps");
    auto dead=seed[1];dead.outcomes[9]=Dead;
    check(!accurateDomain(dead,bounds[1],10)[9],"recorded dead outcomes cannot be resurrected by window geometry");
    AccuratePlan virtualPair(bounds[1],{},10,xMask);int virtualTrials=0;
    while(auto trial=virtualPair.next()){virtualPair.accept(trial->first!=1);++virtualTrials;}
    check(virtualTrials==4&&virtualPair.r[0]==0&&virtualPair.r[9]==21&&virtualPair.r[11]==0,"virtual successor optimization also respects the fast x domain");
    auto key=profileFileName("macro",Config{10,false,false,true},"level");
    check(key.find("domains4")!=std::string::npos&&key!=profileFileName("macro",Config{10,false,false,true},"level",3),"old y-clipped pairs cannot become new cached results");
}
void conditionalSearch(){
    Bounds full{-10,10,-10,10,true};std::vector<int> mask(21);
    for(int x=-3;x<=2;++x)mask[x+10]=1;
    AccuratePlan shifted(full,full,10,mask);
    std::vector<std::pair<int,int>> order;
    while(auto trial=shifted.next()){
        order.push_back(*trial);auto [x,y]=*trial;shifted.accept(y>=x-1&&y<=x+2);
    }
    std::vector<int> oldTriangle(21);
    for(int x=-3;x<=2;++x){
        for(int y=-1;y<=2;++y)if(y>=x-1&&y<=x+2)++oldTriangle[x+10];
        check(shifted.r[x+10]==4,"shifted four-frame windows retain width four for every fixed x");
    }
    check(oldTriangle==std::vector<int>({0,0,0,0,0,0,0,1,2,3,4,3,2,0,0,0,0,0,0,0,0}),"clipping a translated window to the original fast y mask reproduces the submitted triangular R");
    check(order[0]==std::pair{-3,0}&&order[1]==std::pair{-3,1}&&order[2]==std::pair{-3,-1},"each x searches 0,+1,-1 before expanding around its first survivor");
    // An independently supplied exhaustive oracle for every possible single
    // interval, including no survivors and bounds clipped by neighbours.
    for(int lo=-3;lo<=0;++lo)for(int hi=0;hi<=3;++hi)
        for(int left=lo;left<=hi+1;++left)for(int right=left-1;right<=hi;++right){
            Bounds bx{0,0,0,0,true},by{double(lo),double(hi),lo,hi,true};AccuratePlan p(bx,by,3);
            std::set<std::pair<int,int>> probes;
            while(auto t=p.next()){
                check(t->second>=lo&&t->second<=hi&&probes.insert(*t).second,"adaptive probes stay within midpoint bounds and are never repeated");
                p.accept(t->second>=left&&t->second<=right);
            }
            auto const& row=p.rows.front();
            int expected=0;
            if(row.anchor)for(int y=lo;y<=hi;++y)if(y>=left&&y<=right&&std::abs(y-*row.anchor)<=3)++expected;
            check(p.r[3]==expected&&p.rows.size()==1,"search and both scans handle every connected interval, empty rows and clipped endpoints");
        }
}
void pairJSONRoundtrip(){
    Macro m;m.first=0;m.last=200;m.inputs={event(20,true),event(60,false),event(100,true)};
    auto bounds=intervals(m,2);std::vector<int> mask(5,1),r(5,5);
    PairMeasurement pair{{0,1,{},200},r,accurateCalc(r,2),"roundtrip",mask,mask};
    pair.baselineVerified=true;
    auto saved=encodePairResult(pair,m);
    check(saved["c1"]["index"].as<std::size_t>().unwrap()==0,"input index zero remains a real event");
    check(saved["c3"].isNull(),"absent successors serialize as JSON null, never default empty objects");
    auto reparsed=matjson::Value::parse(saved.dump());check(bool(reparsed),"pair JSON parses after writing");
    auto loaded=decodePair(reparsed.unwrap(),m,2,bounds);
    check(loaded.pair==pair.pair&&loaded.r==r&&loaded.value==pair.value&&loaded.baselineVerified,"verified completed pair survives actual JSON serialization and reload");
    auto legacy=saved;legacy.erase("baseline-verified");
    check(!decodePair(legacy,m,2,bounds).baselineVerified,"legacy counts remain readable but are not marked repeatability-verified");
    saved["c3"]=matjson::Value(); // Exact malformed sentinel written by v1.1.2.
    check(decodePair(saved,m,2,bounds).pair==pair.pair,"legacy empty-object c3 reloads without asking it for index");
    pair.pair={2,{},{},200};pair.yMask.clear();saved=encodePairResult(pair,m);
    check(saved["c2"].isNull()&&saved["c3"].isNull(),"the final virtual pair writes both successors as null");
    saved["c2"]=matjson::Value();saved["c3"]=matjson::Value();
    loaded=decodePair(saved,m,2,bounds);
    check(!loaded.pair.second&&!loaded.pair.third&&loaded.r==r,"the last pair from an existing experiment is recoverable");
    saved["c2"]=matjson::makeObject({{"frame",60}});bool rejected=false;
    try{(void)decodePair(saved,m,2,bounds);}catch(std::exception const&){rejected=true;}
    check(rejected,"a nonempty malformed real event is not silently treated as virtual");
    // Current rows may extend past c2's old independent fast mask. Save the
    // actual probes, not merely the final width, and check them on reload.
    AccuratePlan plan(bounds[0],bounds[1],2,mask);
    while(auto t=plan.next())plan.accept(std::abs(t->second-t->first)<=1);
    std::vector<int> oldYMask{0,0,1,0,0};
    PairMeasurement current{{0,1,{},200},plan.r,accurateCalc(plan.r,2),"conditional",mask,oldYMask,true,plan.rows};
    auto json=matjson::Value::parse(encodePairResult(current,m).dump()).unwrap();
    auto restored=decodePair(json,m,2,bounds,4);
    check(restored.rows==current.rows&&restored.r==current.r&&restored.r[2]>1,"conditional row probes and widths beyond the old y mask round-trip without truncation");
    auto missing=json;missing["row-tests"]=matjson::Value::array();rejected=false;
    try{(void)decodePair(missing,m,2,bounds,4);}catch(std::exception const&){rejected=true;}
    check(rejected,"current caches cannot resume a pair with missing completed row evidence");
    auto corrupt=json;corrupt["row-tests"][0]["outcomes"][0]=int(Dead);rejected=false;
    try{(void)decodePair(corrupt,m,2,bounds,4);}catch(std::exception const&){rejected=true;}
    check(rejected,"a saved conditional width must agree with the observations that produced R");
}
void groupedStatistics(){
    std::array<double,11> widths{.499,.5,1.499,1.5,2.5,3.5,4.5,6.5,8.5,11.5,16.5};
    std::array<std::size_t,11> buckets{0,1,1,2,3,4,5,6,7,8,9};
    std::vector<Measurement> measurements;
    for(std::size_t i=0;i<widths.size();++i){
        check(histogramBucket(widths[i])==buckets[i],"statistics round raw widths exactly once at group boundaries");
        Measurement m;m.complete=true;m.windows={{0,widths[i],widths[i],false,false,true}};measurements.push_back(m);
    }
    auto counts=windowHistogram(measurements);
    for(std::size_t i=0;i<counts.size();++i)check(counts[i]==(i==1?2u:1u),"each window is counted once in its requested group");
    check(std::string(histogramLabel(8))=="12-16"&&std::string(histogramLabel(9))=="17+","large windows occupy separate statistics rows");
    check(histogramColor(0)==std::array<std::uint8_t,3>{255,40,150}&&histogramColor(1)==windowStyle(1).color,"CBF 0 is rose pink and all rounded 1 values are red");
    Measurement pending;pending.windows={{0,3,3,false,false,true}};measurements.push_back(pending);
    Measurement wide;wide.complete=true;wide.ignored=true;measurements.push_back(wide);
    check(windowHistogram(measurements)==counts,"unfinished and unknown >F entries do not invent exact statistics");
    Macro skipSource;skipSource.last=80;skipSource.inputs={event(20,true)};
    Profile skipProfile;skipProfile.hash="skip";skipProfile.config={10,true,true};
    wide.outcomes.assign(21,Unknown);wide.outcomes[10]=Alive;
    wide.display="8.25";skipProfile.results={wide};
    auto editedSkip=decodeProfile(encodeProfile(skipProfile,skipSource),skipSource,"skip");
    auto skipMarkers=windowMarkers(editedSkip,skipSource,false);
    check(editedSkip.results[0].ignored&&editedSkip.results[0].windows.empty()&&skipMarkers.size()==1&&
        skipMarkers[0].label=="8.25"&&!skipMarkers[0].wide&&windowHistogram(editedSkip.results,10)[6]==1,
        "a manual width on a skipped measurement survives saving and becomes visible without replacing the skip");
    editedSkip.results[0].display="10.25";
    check(windowMarkers(editedSkip,skipSource,false).empty(),"an above-F manual value keeps its normal hidden behavior");
    editedSkip.results[0].display.clear();
    auto wideMarkers=windowMarkers(editedSkip,skipSource,true);
    check(wideMarkers.size()==1&&wideMarkers[0].wide&&wideMarkers[0].label==">10","clearing the manual field shows the original skipped status");
    measurements[0].display="17";auto edited=windowHistogram(measurements);
    check(edited[0]==0&&edited[9]==2&&measurements[0].windows.front().width==.499,"display edits update the visible statistics without altering measurements");
    Measurement accurate;accurate.complete=true;accurate.accurateWidth=16;
    check(windowHistogram({accurate})[8]==1,"accurate derived values contribute to grouped counts");
    check(!visibleMeasurement(accurate,10)&&windowHistogram({accurate},10)[8]==0,"values above F are excluded even when an accurate result has a numeric value");
    check(histogramLabel(7,10)=="9-10"&&histogramLabel(7,9)=="9"&&histogramLabel(7,8).empty(),"statistics labels truncate to F and groups wholly above F disappear");
    check(histogramLabel(8,12)=="12"&&histogramLabel(9,20)=="17-20","all higher groups obey the same radius cap");
    accurate.accurateWidth=21;accurate.display="1";
    check(!visibleMeasurement(accurate,10),"a display override cannot expose an excluded infinite default");
    accurate.accurateWidth=3;accurate.display="11";
    check(!visibleMeasurement(accurate,10),"an appearance override above F also stays hidden");
    ReplayStatistics replay;replay.reset(measurements.size());
    check(replay.counts==WindowHistogram{},"Replay starts with all-zero counts even when results are already loaded");
    measurements[0].display.clear();
    check(replay.visit(0,measurements,10)==0&&replay.counts[0]==1,"encountering a 0.499f input counts the CBF zero group using the raw value");
    check(!replay.visit(0,measurements,10)&&replay.counts[0]==1,"a repeated encounter never double-counts one input");
    check(replay.visit(1,measurements,10)==1&&replay.counts[1]==1,"a 0.5f input counts the red 1 group");
    check(!replay.visit(10,measurements,10)&&!replay.visit(measurements.size()-1,measurements,10),"above-F and ignored windows never increment Replay counters");
    replay.reset(measurements.size());
    check(replay.visit(7,measurements,10)==6&&replay.counts[6]==1&&replay.counts[0]==0,"starting Replay mid-level counts encountered events only; restarting clears the previous run");
}
void trialIsolation(){
    struct Effects {
        std::unordered_map<int,int> m_itemCountMap,m_persistentItemCountMap,m_timerItemMap;
        std::unordered_set<int> m_persistentTimerItemSet;
    } effects;
    effects.m_itemCountMap={{1,4}};effects.m_persistentItemCountMap={{1,4}};
    effects.m_timerItemMap={{2,100}};effects.m_persistentTimerItemSet={2};
    TrialItems<Effects> anchor;anchor.capture(&effects);
    for(int i=0;i<4;++i){
        effects.m_itemCountMap[1]+=10;effects.m_persistentItemCountMap[1]+=10;
        effects.m_timerItemMap[2]+=200;effects.m_persistentTimerItemSet.insert(3);
        anchor.restore(&effects);
        check(effects.m_itemCountMap[1]==4&&effects.m_persistentItemCountMap[1]==4&&effects.m_timerItemMap[2]==100&&effects.m_persistentTimerItemSet==std::unordered_set<int>{2},"retries rewind persistent item/timer state instead of accumulating prior trial effects");
    }
    std::vector<int> reported{0,0,0,0,0,0,0,1,2,3,4,3,2,0,0,0,0,0,0,0,0};
    auto value=accurateCalc(reported,10);
    check(value.f1==3&&value.f2==3,"the reported triangle really optimizes to (3,3); it must not be inflated to match independent fast widths");
}
void macroTiming(){
    Macro m;m.first=18812;m.last=20328;m.name="timing";m.level="same-level";m.initial[0][0]=true;
    m.initialButtons.emplace();(*m.initialButtons)[0].jumpBuffered=false;(*m.initialButtons)[0].ringJump=true;(*m.initialButtons)[0].stateJumpBuffered=255;
    Input a{18837,true,false,1,27589.171875f,249.8261260986328f,false};a.phase=InputPhase::Queue;
    a.reference=InputReference{78.48579866858261,-1.2345678901234567};m.inputs.push_back(a);
    auto json=encodeMacro(m);auto loaded=decodeMacro(matjson::Value::parse(json.dump()).unwrap());
    check(loaded.version==3&&loaded.inputs[0].phase==InputPhase::Queue&&loaded.inputs[0].reference==a.reference,"v3 keeps exact execution phase and double-precision reference state through actual JSON");
    check(loaded.inputs[0].x==a.x&&loaded.inputs[0].y==a.y&&!loaded.inputs[0].nativePlayer1,"serialization preserves native float coordinates and the original controller route");
    check(loaded.initial[0][0]&&loaded.initialButtons==m.initialButtons&&!(*loaded.initialButtons)[0].jumpBuffered,"holding and an already-consumed jump buffer remain distinct at macro start");
    auto bad=json;bad["events"][0].erase("phase");bool rejected=false;
    try{(void)decodeMacro(bad);}catch(std::exception const&){rejected=true;}
    check(rejected,"a v3 event cannot silently lose its execution phase");
    m.version=2;auto legacy=encodeMacro(m);loaded=decodeMacro(legacy);
    check(loaded.version==2&&loaded.inputs[0].phase==InputPhase::TickStart&&!loaded.inputs[0].reference&&!loaded.initialButtons,"old macros retain their original playback convention without guessing lost phases");
    check(encodeMacro(loaded).dump()==legacy.dump(),"legacy canonical encoding and therefore existing cache hashes remain stable");
    Macro phases;phases.first=0;phases.last=100;
    constexpr std::array nativePhases{InputPhase::TickStart,InputPhase::CommandStart,InputPhase::Queue,InputPhase::QueueEnd,InputPhase::CommandEnd};
    for(auto phase:nativePhases){auto e=event(10,true);e.phase=phase;phases.inputs.push_back(e);}
    check(validate(phases).empty(),"all native phases can be recorded in one integer physics tick");
    for(int batch:{1,2,16,1200}){
        auto schedule=trialSchedule(phases,0);std::size_t cursor=0;std::vector<std::size_t> delivered;
        for(int begin=0;begin<20;begin+=batch)for(int frame=begin;frame<std::min(20,begin+batch);++frame)
            for(auto phase:nativePhases){
                while(cursor<schedule.size()){
                    auto item=schedule[cursor];auto decision=inputDispatchState(item.time,phases.inputs[item.index].phase,frame,phase);
                    if(decision==DispatchState::Future)break;
                    check(decision==DispatchState::Due&&frame==10&&phase==phases.inputs[item.index].phase,"playback dispatches each event at its recorded native stage");
                    delivered.push_back(item.index);++cursor;
                }
            }
        check(delivered==std::vector<std::size_t>({0,1,2,3,4}),"render/acceleration batching cannot change event order, tick or execution phase");
    }
    check(inputDispatchState(10,InputPhase::Queue,10,InputPhase::TickStart)==DispatchState::Future,"queued manual input is never replayed before native tick preparation");
    check(inputDispatchState(10,InputPhase::Queue,10,InputPhase::CommandEnd)==DispatchState::Missed,"a skipped native stage is detected instead of silently replaying input late");
    check(inputDispatchState(10.25,InputPhase::Queue,10,InputPhase::TickStart,true)==DispatchState::Due,"CBF continuous injection still uses exact scheduled fractional time");
    std::swap(phases.inputs[0],phases.inputs[2]);check(!validate(phases).empty(),"unsupported backwards phases within one recorded tick are rejected");
    // Input offsets can create ties between events originally on separate
    // ticks. The order in the macro wins over a native phase inversion.
    phases.inputs={event(10,true),event(12,false)};phases.inputs[0].phase=InputPhase::Queue;
    auto tied=pairSchedule(phases,0,InputPair{0,1,{},100},1,-1);
    check(tied[0].index==0&&tied[1].index==1&&tied[0].phase==InputPhase::Queue&&tied[1].phase==InputPhase::Queue,"same-tick phases move forward as needed to preserve macro order");
    check(inputDispatchState(tied[0].time,tied[0].phase,11,InputPhase::CommandStart)==DispatchState::Future&&
        inputDispatchState(tied[0].time,tied[0].phase,11,InputPhase::Queue)==DispatchState::Due&&
        inputDispatchState(tied[1].time,tied[1].phase,11,InputPhase::Queue)==DispatchState::Due,"both ordered inputs can be executed at the same native command stage");
    auto safe=intervals(phases,3);
    check(safe[0].hi==3&&safe[1].lo==-3,"both ranges include close neighbours");
    check(pairTimingLegal(phases,InputPair{0,1,{},100},1,-1),"overlapping pair ranges can schedule both events on the same frame");
    check(pairTimingLegal(phases,InputPair{0,1,{},100},1,0),"a shifted pair with exactly one frame separation remains legal");
}
void optimizeCommittedPrefix(){
    Macro original;original.name="rolling";original.level="revision";original.first=0;original.last=160;
    original.inputs={event(20,true),event(34,false),event(80,true),event(110,false)};
    original.optimization=OptimizationProgress{OptimizationVersion,10,"revision","source","source",0,false,{}};
    auto startBounds=intervals(original,10);Frame first=20+static_cast<Frame>(std::floor(startBounds[0].left));
    auto initialKey=optimizationPrefixKey(original,first,"revision");
    auto one=optimizationCandidate(original,0,5,10);
    check(optimizationPrefixKey(one,first,"revision")==initialKey,"a candidate may reuse the snapshot strictly before its own legal shift interval");
    std::vector<int> r1(21);r1[10]=1;for(int x=3;x<=7;++x)r1[x+10]=5;
    check(optimizationCenter(r1,10)==5,"first regression input selects the +5 midpoint");
    one=optimizationCommit(one,OptimizationStep{0,20,25,1,2,r1,3,7,5});one.optimization->workingHash="one";
    auto loaded=decodeMacro(matjson::parse(encodeMacro(one).dump()).unwrap());
    check(loaded.inputs[0].frame==25&&loaded.optimization->next==1,"the first committed time and resume index are saved before starting input two");
    auto nextBounds=intervals(loaded,10);Frame frontier=34+static_cast<Frame>(std::floor(nextBounds[1].left));
    check(frontier==24,"the next checkpoint boundary is the target's time minus F, even before the preceding input");
    auto oldKey=optimizationPrefixKey(original,26,"revision"),newKey=optimizationPrefixKey(loaded,26,"revision");
    check(oldKey!=newKey,"a checkpoint from the old prefix is rejected even at the exact same frame");
    auto prefixMotion=[](Macro const& m,Frame stop){
        int height=0;bool held=false;std::size_t cursor=0;
        for(Frame f=m.first;f<stop;++f){while(cursor<m.inputs.size()&&m.inputs[cursor].frame==f)held=m.inputs[cursor++].down;if(held)++height;}
        return height;
    };
    check(holdingBefore(original,26)==holdingBefore(loaded,26)&&prefixMotion(original,26)==6&&prefixMotion(loaded,26)==1,"equal Holding does not mean equal physical state after an earlier input was optimized");
    auto two=optimizationCandidate(loaded,1,-2,10);
    check(optimizationPrefixKey(two,frontier,"revision")==optimizationPrefixKey(loaded,frontier,"revision"),"input two can restore before either changed input");
    auto schedule=trialSchedule(two,frontier);
    check(inputsBefore(two,frontier)==0&&schedule.size()==two.inputs.size()&&schedule.front().time==25&&schedule[1].time==32,"validation replays the already optimized click at its updated time");
    std::vector<int> r2(21);for(int x=-4;x<=0;++x)r2[x+10]=5;
    two=optimizationCommit(two,OptimizationStep{1,34,32,2,3,r2,-4,0,-2});two.optimization->workingHash="two";
    two=decodeMacro(matjson::parse(encodeMacro(two).dump()).unwrap());
    check(two.inputs[0].frame==25&&two.inputs[1].frame==32&&two.optimization->next==2,"successive serialized commits preserve ALL preceding optimized input times");
    check(prefixMotion(two,70)==7&&prefixMotion(loaded,70)==9,"the next checkpoint must be rebuilt after the newly modified release, not taken from the previous macro");
    auto presentation=two;presentation.name="different";presentation.last+=50;presentation.inputs[0].x=123;presentation.inputs[0].reference=InputReference{.123,9.};
    check(optimizationPrefixKey(presentation,70,"revision")==optimizationPrefixKey(two,70,"revision"),"reference resampling, names and completion time do not invalidate a physically identical prefix");
    auto edited=two;edited.inputs[0].nativePlayer1=!edited.inputs[0].nativePlayer1;
    check(optimizationPrefixKey(edited,70,"revision")!=optimizationPrefixKey(two,70,"revision"),"native route changes invalidate a saved physical prefix");
    check(optimizationPrefixKey(two,70,"edited-level")!=optimizationPrefixKey(two,70,"revision"),"checkpoints cannot cross a measured level revision");
    Macro tied; tied.first=0;tied.last=40;tied.inputs={event(10,true),event(10,false)};tied.inputs[1].phase=InputPhase::Queue;
    auto key=optimizationPrefixKey(tied,10,"revision");tied.inputs[0].phase=InputPhase::CommandStart;
    check(inputsBefore(tied,10)==0&&optimizationPrefixKey(tied,10,"revision")==key,"a pre-tick checkpoint has executed none of that frame's phases");
    tied.inputs[0].frame=9;check(optimizationPrefixKey(tied,10,"revision")!=key,"moving an input before a checkpoint invalidates it");
}
void optimizeAlgorithm(){
    check(Config{2,true,false,false,true}.mode()=="optimize"&&Config{2,true,false,false,true}.key()=="optimize-F2","optimize is distinct from FW measurement modes");
    check(optimizationCenter({0,3,3,3,0},2)==0,"an odd optimal interval uses its single middle offset");
    check(optimizationCenter({0,2,4,3,2},2)==0,"an even interval prefers the middle with larger R, including its lower middle");
    check(optimizationCenter({0,2,3,4,2},2)==1,"an even interval can prefer its upper middle by larger R");
    check(optimizationCenter({0,2,3,3,2},2)==1,"equal middle counts choose the larger x");
    check(optimizationCenter({2,2,0,0,0},2)==-1,"negative even intervals use their actual middle offsets without rounding toward zero");
    bool rejected=false;try{(void)optimizationCenter({0,0,0,0,0},2);}catch(std::exception const&){rejected=true;}
    check(rejected,"an all-dead pair cannot create a fake optimize choice");
    Macro m;m.name="source";m.level="level";m.first=0;m.last=200;
    m.inputs={event(20,false),event(40,true),event(60,true),event(80,false),event(100,true),event(120,false)};
    auto bounds=intervals(m,2);std::vector<Measurement> seed(m.inputs.size());
    for(std::size_t i=0;i<seed.size();++i){seed[i].index=i;seed[i].complete=true;seed[i].ignored=true;}
    seed[3].ignored=false;seed[3].windows={{-1,0,2,false,false,true}};
    seed[5].ignored=false;seed[5].windows={{0,0,1,false,false,true}};
    seed[0].complete=false; // c1 may even be an ineffective release.
    auto first=optimizationPair(m,bounds,seed,2,0);
    check(first.first==0&&first.second==3&&first.third==5&&first.until==120,"only partner search filters >F; intervening wide inputs are skipped for c2/c3");
    auto longer=m;longer.inputs.push_back(event(150,true));auto partial=seed;partial.emplace_back();
    check(optimizationReadyPair(longer,intervals(longer,2),partial,2,0).has_value()&&!optimizationReadyPair(longer,intervals(longer,2),partial,2,4),"fast filtering stops once c2/c3 are known but never assumes an unknown intervening input is wide");
    for(std::size_t i=0;i<m.inputs.size();++i)check(optimizationPair(m,bounds,seed,2,i).first==i,"every input gets its own optimize step, including >F and redundant release inputs");
    auto last=optimizationPair(m,bounds,seed,2,5);
    check(!last.second&&!last.third&&last.until==200,"the last input uses virtual infinite-tolerance successors");
    auto missing=seed;missing[2].complete=false;rejected=false;
    try{(void)optimizationPair(m,bounds,missing,2,0);}catch(std::exception const&){rejected=true;}
    check(rejected,"unknown fast data is not mistaken for >F during optimize partner selection");
    AccuratePlan wide(bounds[0],{},2);int count=0;
    while(auto t=wide.next()){wide.accept(true);++count;}
    check(count==5&&wide.r==std::vector<int>(5,5),"optimize c1 has no fast x mask and tests its entire legal interval even for an ineffective input");
    for(auto& e:m.inputs)e.reference=InputReference{e.frame/240.,1.25};
    auto physics=canonicalMacro(m).dump();
    m.optimization=OptimizationProgress{OptimizationVersion,2,"level","original-hash","original-hash",0,false,{}};
    check(canonicalMacro(m).dump()==physics,"adding resume metadata cannot change a macro's physics hash or invalidate valid fast data");
    std::vector<int> r{0,2,3,3,2};auto best=accurateCalc(r,2);
    auto candidate=optimizationCandidate(m,0,1,2);
    check(m.inputs[0].frame==20&&candidate.inputs[0].frame==21&&candidate.optimization->next==0,"a proposed midpoint does not change the committed macro or progress");
    check(!candidate.inputs[0].reference&&!candidate.inputs.back().reference&&m.inputs.back().reference.has_value(),"candidate trajectories drop obsolete reference states without modifying the previous verified version");
    OptimizationStep step{0,20,21,first.second,first.third,r,best.left,best.right,1};
    auto committed=optimizationCommit(candidate,step);committed.optimization->workingHash="committed-hash";
    auto read=decodeMacro(matjson::Value::parse(encodeMacro(committed).dump()).unwrap());
    check(read.optimization==committed.optimization&&read.optimization->next==1&&read.inputs[0].frame==21,"one serialized macro contains both the changed input and its exact next-input resume index");
    check(read.optimization->steps.front().r==r&&read.optimization->steps.front().partner==3,"optimize history retains the actual R and partner identity used to choose the midpoint");
    check(canResumeOptimization(read,2,"level","committed-hash")&&!canResumeOptimization(read,3,"level","committed-hash")&&!canResumeOptimization(read,2,"edited","committed-hash")&&!canResumeOptimization(read,2,"level","changed-hash"),"hot start requires matching F, level, content hash and complete progress");
    auto oldDistancePolicy=read;oldDistancePolicy.optimization->version=7;
    check(!canResumeOptimization(decodeMacro(encodeMacro(oldDistancePolicy)),2,"level","committed-hash"),"fixed-distance optimize history remains readable but does not hot-start the new rule");
    rejected=false;try{(void)optimizationCommit(committed,step);}catch(std::exception const&){rejected=true;}
    check(rejected,"a completed input cannot be committed twice after hot start");
    auto copy=duplicateMacroData(committed);
    auto renamed=renamedMacroData(committed,"  My optimized macro  ");
    check(renamed.name=="My optimized macro"&&committed.name=="source","rename trims edge whitespace and preserves the source object");
    check(canonicalMacro(renamed).dump()==canonicalMacro(committed).dump()&&renamed.optimization==committed.optimization,"rename keeps profile identity, physics and optimize hot-start progress");
    auto renamedRead=decodeMacro(encodeMacro(renamed));
    check(renamedRead.name==renamed.name&&renamedRead.inputs.size()==committed.inputs.size()&&renamedRead.optimization==committed.optimization,"renamed macro persists without modifying input data");
    for(auto name:{std::string(" \t "),std::string("a\nb"),std::string(81,'a')}){
        bool rejected=false;try{renamedMacroData(committed,name);}catch(std::invalid_argument const&){rejected=true;}check(rejected,"reject empty, multiline and overly long names");
    }
    check(!copy.optimization&&copy.name=="source (copy)"&&canonicalMacro(copy).dump()==canonicalMacro(committed).dump(),"Duplicate creates an independent named copy with identical events/state and fresh optimize progress");
    auto corrupt=encodeMacro(committed);corrupt["optimization"]["next-input"]=2;rejected=false;
    try{(void)decodeMacro(corrupt);}catch(std::exception const&){rejected=true;}
    check(rejected,"a partial/corrupt commit cannot claim another optimized input");
    rejected=false;try{(void)optimizationCandidate(m,1,3,2);}catch(std::exception const&){rejected=true;}
    check(rejected,"optimization never moves an input outside its legal measurement interval");
    // Resume through every remaining input, leaving each centered at zero.
    auto current=committed;
    for(std::size_t i=1;i<m.inputs.size();++i){
        auto pair=optimizationPair(current,intervals(current,2),seed,2,i);
        auto pending=optimizationCandidate(current,i,0,2);
        OptimizationStep next{i,current.inputs[i].frame,current.inputs[i].frame,pair.second,pair.third,std::vector<int>(5,5),-2,2,0};
        current=optimizationCommit(pending,next);current.optimization->workingHash="new-hash";
        current=decodeMacro(matjson::Value::parse(encodeMacro(current).dump()).unwrap());
        check(current.optimization->next==i+1,"serialized hot starts advance exactly one input at a time");
    }
    check(current.optimization->finished&&current.optimization->steps.size()==m.inputs.size(),"optimize completion means every input, not only narrow inputs, was committed");
}
matjson::Value testJSONFile(char const* path){
    std::ifstream file(path,std::ios::binary);check(bool(file),"diagnostic JSON file opens");
    std::string text{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
    auto parsed=matjson::Value::parse(text);check(bool(parsed),"diagnostic JSON parses");return parsed.unwrap();
}
void macroImportRegression(){
    auto imported=decodeMacroImport(R"({"framerate":120,"duration":0.5,"inputs":[
        {"frame":4,"btn":1,"2p":false,"down":true},
        {"frame":4,"btn":1,"2p":false,"down":false},
        {"frame":5,"btn":2,"2p":true,"down":true}
    ]})","Imported","target-level");
    check(imported.level=="target-level"&&imported.name=="Imported"&&imported.first==0&&imported.last==120,
        "foreign replay uses the current revision and duration on the native 240 Hz timeline");
    check(imported.inputs.size()==3&&imported.inputs[0].frame==6&&imported.inputs[1].frame==6&&
        imported.inputs[0].down&&!imported.inputs[1].down&&imported.inputs[2].frame==8&&
        imported.inputs[2].button==2&&imported.inputs[2].player2&&!imported.inputs[2].nativePlayer1,
        "conversion preserves same-frame order and the native player/controller route");
    auto zbot=decodeMacroImport(R"({"framerate":240,"inputs":[
        {"frame":0,"btn":1,"2p":false,"down":false},
        {"frame":1,"btn":1,"2p":false,"down":true},
        {"frame":3957,"btn":1,"2p":false,"down":true},
        {"frame":3983,"btn":1,"2p":false,"down":false}
    ]})","zBot timing","target-level");
    check(zbot.inputs[0].frame==0&&zbot.inputs[1].frame==0&&!zbot.inputs[0].down&&zbot.inputs[1].down,
        "source frames 0 and 1 are due in order on the first native button queue");
    check(zbot.inputs[2].frame==3956&&zbot.inputs[3].frame==3982&&zbot.last==3983,
        "Sonic Wave Infinity's release is dispatched inside the f3982 update");
    for(auto const& input:zbot.inputs){
        check(input.phase==InputPhase::QueueEnd&&
            inputDispatchState(input.frame,input.phase,input.frame,InputPhase::Queue)==DispatchState::Future&&
            inputDispatchState(input.frame,input.phase,input.frame,InputPhase::QueueEnd)==DispatchState::Due,
            "imported inputs execute after the native queue and before the following physics update");
    }
    auto reopened=decodeMacroImport(encodeMacro(imported).dump(),"different-name","different-level");
    check(reopened.name==imported.name&&canonicalMacro(reopened).dump()==canonicalMacro(imported).dump(),
        "exported native macros reimport with their own name and level intact");
    for(auto bytes:{std::string("GDR\2\0",5),std::string("\x81\xa6inputs\xdd\xff\xff\xff\xff",13),
        std::string(R"({"framerate":0,"inputs":[{"frame":0,"btn":1,"2p":false,"down":true}]})")}){
        bool rejected=false;
        try{(void)decodeMacroImport(bytes,"bad","target");}catch(std::exception const&){rejected=true;}
        check(rejected,"truncated headers, invalid MessagePack lengths and impossible timing are rejected");
    }
}
Macro importReplayFile(char const* path,char const* name,char const* level){
    std::ifstream file(path,std::ios::binary);check(bool(file),"replay file opens");
    std::string bytes{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
    return decodeMacroImport(bytes,name,level);
}
void verifyImportedSamples(char const* gdr2Path,char const* gdrPath){
    auto load=[](char const* path){
        auto macro=importReplayFile(path,path,"sonic-wave");
        auto duplicate=decodeMacro(encodeMacro(macro));
        check(canonicalMacro(duplicate).dump()==canonicalMacro(macro).dump(),"attached replay round-trips in native format");
        return macro;
    };
    auto mega=load(gdr2Path),zbot=load(gdrPath);
    check(mega.inputs.size()==626&&zbot.inputs.size()==626&&mega.last==28940&&zbot.last==28940,"both attached Sonic Wave files decode to the expected input count and duration");
    check(mega.inputs.front().frame==0&&!mega.inputs.front().down&&mega.inputs[1].frame==182&&mega.inputs[1].down&&
        mega.inputs.back().frame==28939&&!mega.inputs.back().down,"attached replay input edges map to the native physics ticks");
    check(canonicalMacro(mega).dump()==canonicalMacro(zbot).dump(),"Mega Hack and zBot attachments describe identical native inputs, phases and timing");
    std::cout<<"Both attachments converted and round-tripped: 626 identical inputs, f0 to f28939\n";
}
void validateSavedProfile(char const* macroPath,char const* resultPath){
    auto recording=testJSONFile(macroPath),profile=testJSONFile(resultPath);auto m=decodeMacro(recording);
    int radius=profile["F"].as<int>().unwrap();auto bounds=intervals(m,radius);
    std::vector<Measurement> results(m.inputs.size());for(auto& r:results)r.accurateWidth=2*radius+1;
    std::size_t count=0;
    int algorithm=profile["accurate-version"].as<int>().unwrap();
    for(auto const& row:profile["pairs"].asArray().unwrap()){auto pair=decodePair(row,m,radius,bounds,algorithm);applyPairWidths(results,pair,radius);++count;}
    for(auto const& row:profile["measurements"].asArray().unwrap()){
        auto i=row["index"].as<std::size_t>().unwrap();check(results.at(i).accurateWidth==row["accurate-width"].as<int>().unwrap(),"saved summary matches all recovered pair minima");
    }
    std::cout<<"Validated "<<count<<" recovered pairs and saved summary minima\n";
}
void endpointPathRegression(){
    check(endpointDistanceLimit(0,10)==15&&endpointDistanceLimit(1,10)==15,
        "stationary and slow players use the half-cube tolerance");
    check(endpointDistanceLimit(6,10)==66&&endpointDistanceLimit(-6,20)==126,
        "use the magnitude of vertical travel for exactly F+1 240 Hz ticks");
    check(endpointDistanceLimit(NAN,10)==15,"invalid velocity does not remove the half-cube bound");
    PlayerCenters dualReference;dualReference.active={true,true};
    dualReference.position={PlayerCenters::Point{10,90},PlayerCenters::Point{20,75}};
    ReferencePath dualPath;dualPath.add(100,dualReference);
    auto dualActual=dualReference;dualActual.position[0].y+=126;dualActual.position[1].x+=15;
    PathDistanceLimits dualLimits{endpointDistanceLimit(-6,20),endpointDistanceLimit(0,20)};
    check(dualPath.endpoint(100)->within(dualActual,dualLimits),"fast and slow players can both pass at their own distance boundary");
    dualActual.position[1].y+=1;
    check(!dualPath.endpoint(100)->within(dualActual,dualLimits),"a fast player cannot lend its allowance to a slow partner; judge Euclidean distance");
    PlayerCenters origin;origin.position[0]={100,200};
    auto actual=origin;actual.position[0]={118,224};
    check(centersWithin(actual,origin,30),"one cube at exactly the Euclidean limit still survives");
    actual.position[0].y=224.001;check(!centersWithin(actual,origin,30),"a living player beyond the endpoint radius is rejected");
    check(centersWithin(actual,origin,31),"endpoint distance is configurable");
    actual=origin;actual.active[1]=true;check(!centersWithin(actual,origin,30),"wrong dual mode cannot silently pass path validation");
    origin.active[1]=true;origin.position[1]={400,500};actual=origin;actual.position[1].x+=31;
    check(!centersWithin(actual,origin,30),"the second active player's endpoint is checked");
    actual=origin;actual.position[0].x=std::numeric_limits<double>::quiet_NaN();
    check(!centersWithin(actual,origin,30),"nonfinite player centers fail closed");
    ReferencePath path;path.add(100,origin);actual=origin;actual.position[0].x+=5;path.add(101,actual);
    check(path.at(100)->position[0].x==100&&path.at(101)->position[0].x==105,"compare the exact decision frame, not the nearest recorded input");
    check(!path.at(99)&&!path.at(102),"missing reference data is not an assumed survivor");
    auto fraction=path.endpoint(100.4);check(fraction&&fraction->interpolated&&std::abs(fraction->centers.position[0].x-102)<1e-10,"fractional distance checks interpolate the one existing baseline without another control trial");
    auto between=origin;between.position[0].x=102;
    check(fraction->within(between,.1),"small configured limits still interpolate ordinary one-frame motion");
    between.position[1].x+=31;check(!fraction->within(between,30),"fractional references continue to check both active players");
    check(!path.endpoint(99)&&!path.endpoint(102),"interpolation never extrapolates an unfinished reference");
    ReferencePath portal;PlayerCenters left;left.position[0]={0,0};auto right=left;right.position[0]={1000,0};portal.add(10,left);portal.add(11,right);
    check(portal.endpoint(10.5)->within(left,120)&&portal.endpoint(10.5)->within(right,120),"teleport endpoints use actual adjacent states instead of an invented halfway position");
    auto phantom=left;phantom.position[0].x=500;check(!portal.endpoint(10.5)->within(phantom,120),"unobserved mid-teleport positions do not pass the distance guard");
    path.add(101,actual,true);check(path.at(500)->position[0].x==105,"a completed normal route holds its terminal position");
    ReferencePath committed;committed.add(100,origin);committed.add(101,actual);
    auto changed=actual;changed.position[0].x+=29;
    check(centersWithin(changed,*committed.at(101),30)&&!centersWithin(changed,origin,30),"optimized trials must use the newly committed prefix's reference");
    committed.clear();committed.add(101,changed);check(committed.at(101)->position[0].x==134&&!committed.at(100),"newly verified tail replaces prior committed reference");
    AttemptEvidence evidence;evidence.completion=true;evidence.pathDiverged=true;
    check(attemptOutcome(evidence,false,101,101)==false,"endpoint divergence outranks a completion callback");
    {
        PlayerCenters expected;expected.position[0]={100,200};
        ReferencePath baseline;baseline.add(240,expected);
        auto endpoint=baseline.endpoint(240);
        ContinuousPlan search(Bounds{-10,10,-10,10,true},10);int probes=0;
        while(auto offset=search.next()){
            auto candidate=expected;candidate.position[0].x+=40*(*offset);
            AttemptEvidence trial;trial.pathDiverged=!endpoint->within(candidate,120);
            auto outcome=attemptOutcome(trial,false,240,240);
            check(outcome.has_value(),"endpoint distance rejection immediately resolves a candidate, instead of leaving it pending for recovery");
            search.accept(*outcome);++probes;
        }
        check(probes==2+2*CbfBisectionSteps&&!search.wide()&&std::abs(search.window().width-6)<=10./65536.,"CBF bisection continues normally after distant candidates and completes both boundaries");
        IntegerPlan integer(Bounds{-10,10,-10,10,true},10,true);
        while(auto offset=integer.next()){
            auto candidate=expected;candidate.position[0].x+=40*(*offset);
            AttemptEvidence trial;trial.pathDiverged=!endpoint->within(candidate,120);
            integer.accept(*attemptOutcome(trial,false,240,240));
        }
        check(survives(integer.outcomes[7])&&survives(integer.outcomes[13])&&!survives(integer.outcomes[6])&&!survives(integer.outcomes[14]),"integer trials retain the exact 120-unit boundary and reject more distant offsets");
    }
}
void profilePersistenceRegression(){
    Macro macro;macro.level="revision-A";macro.last=100;macro.inputs={event(20,true),event(40,false)};
    Profile profile;profile.config={5,true,true};profile.hash="macro-A";profile.level=macro.level;profile.pathDistance=30;
    profile.results.resize(2);auto& result=profile.results[0];result.index=0;result.complete=true;
    result.outcomes.assign(11,Dead);result.outcomes[5]=Alive;
    result.windows={{-.75,2.4,3.15,false,false,true}};result.hasPosition=true;result.x=123.25;result.y=456.5;
    profile.results[1].index=1;profile.results[1].display="4"; // unfinished row must not reach disk
    auto stored=matjson::Value::parse(encodeProfile(profile,macro).dump()).unwrap();
    auto reopened=decodeProfile(stored,decodeMacro(encodeMacro(macro)),"macro-A","revision-A");
    check(reopened.results[0].complete&&!reopened.results[1].complete&&reopened.results[0].index==0&&reopened.results[0].windows[0].width==3.15&&reopened.pathDistance==30,"restart round trip retains complete CBF data, index and distance setting");
    check(stored["measurements"].asArray().unwrap().size()==1,"partially measured rows cannot overwrite completed results on restart");
    auto filename=profileFileName(profile.hash,profile.config,profile.level);
    check(filename!=profileFileName("macro-B",profile.config,profile.level),"different macros in one level have independent profile identities");
    check(filename!=profileFileName(profile.hash,profile.config,profile.level,4,SolverVersion,31),"distance changes get a separate profile file");
    check(filename!=profileFileName(profile.hash,profile.config,"revision-B"),"edited level results remain separate");
    bool rejected=false;try{decodeProfile(stored,macro,"macro-B");}catch(...){rejected=true;}check(rejected,"another macro's results cannot seed this macro");
    rejected=false;try{decodeProfile(stored,macro,"macro-A","revision-B");}catch(...){rejected=true;}check(rejected,"historical geometry cannot seed a new measurement");
    check(decodeProfile(stored,macro,"macro-A").results[0].complete,"historical geometry is still accessible for explicit display");
    check(reopened.results[0].customLabel.empty()&&!stored["measurements"][0].contains("text-override"),"existing profiles default to an empty optional text label");
    auto labeled=profile;labeled.results[0].customLabel="hold; <test> + * / \"label\" \xe6\xb5\x8b\xe8\xaf\x95";
    auto labeledJSON=matjson::parse(encodeProfile(labeled,macro).dump()).unwrap();
    auto loadedLabel=decodeProfile(labeledJSON,macro,"macro-A","revision-A");
    check(loadedLabel.results[0].customLabel==labeled.results[0].customLabel&&encodeProfile(loadedLabel,macro).dump()==encodeProfile(labeled,macro).dump(),"arbitrary text, punctuation and UTF-8 round trip without changing measured windows");
    check(profileResumeIssue(loadedLabel,profile.hash,profile.config,profile.level,30).empty(),"text editing does not invalidate hot start or change profile identity");
    labeledJSON["measurements"][0]["text-override"]=42;rejected=false;
    try{decodeProfile(labeledJSON,macro,"macro-A","revision-A");}catch(...){rejected=true;}check(rejected,"malformed optional text fields are rejected");
    loadedLabel.results[0].customLabel.clear();
    check(!encodeProfile(loadedLabel,macro)["measurements"][0].contains("text-override")&&markerLabel(loadedLabel.results[0],true)=="3.2","clearing saved text restores the measured marker after reload");
    stored["solver-version"]=8;stored.erase("path-distance-limit");
    auto old=decodeProfile(stored,macro,"macro-A");check(!old.pathDistance&&old.solverVersion==8,"old files remain loadable without inventing a distance criterion");
    check(!encodeProfile(old,macro,99).contains("path-distance-limit"),"editing an old label preserves historical solver semantics");
}
void cbfRecordingRegression(){
    check(!attemptOutcome({},false,20.2,20.25)&&attemptOutcome({},false,20.25,20.25)==true,"fractional survival endpoints are not truncated to an earlier integer frame");
    check(inputDispatchState(std::nextafter(11.,10.),InputPhase::TickStart,10,InputPhase::TickStart,true)==DispatchState::Due,"a fractional event just before a frame boundary is not delayed by an integer-dispatch epsilon");
    check(inputDispatchState(11,InputPhase::TickStart,10,InputPhase::TickStart,true)==DispatchState::Future,"an exact next-frame input stays in the next frame");
    auto time=cbfRecordedTime(120,100.,100.+3./240.,3,100.+1.25/240.);
    check(time.frame==121&&std::abs(time.fraction-.25)<1e-10,"CBF recording maps original timestamps across several physics ticks");
    check(cbfRecordedTime(120,100,101,4,100).fraction==0,"a frame-start event retains zero fraction");
    for(double stamp:{99.,101.,std::numeric_limits<double>::quiet_NaN()}){
        bool rejected=false;try{cbfRecordedTime(0,100,101,4,stamp);}catch(...){rejected=true;}check(rejected,"invalid or out-of-frame timestamps never silently become integer clicks");
    }
    double begin=125000.12345,end=begin+1./240.;
    for(double fraction:{0.,.1234567890123456,.5,std::nextafter(1.,0.)}){
        auto timestamp=cbfPlaybackTimestamp(begin,end,fraction);
        check(timestamp>=begin&&timestamp<end,"playback timestamps remain in the actual quantized QPC interval");
        double expected=fraction==0?CbfBoundaryGuard:fraction;
        check(std::abs((timestamp-begin)/(end-begin)-expected)<1e-7,"timestamp preserves nonzero fractions and applies the explicit frame-start guard");
    }
    Macro macro;macro.version=4;macro.cbf=true;macro.name="CBF recording";macro.level="same-level";macro.last=30;
    macro.inputs={event(10,true),event(10,false),event(20,true),event(29,false)};
    macro.inputs[0].fraction=.1234567890123456;macro.inputs[1].fraction=.875;macro.inputs[2].fraction=.25;macro.inputs[3].fraction=.99;
    auto encoded=encodeMacro(macro);auto reopened=decodeMacro(matjson::Value::parse(encoded.dump()).unwrap());
    check(reopened.version==4&&reopened.cbf&&reopened.inputs[0].fraction==macro.inputs[0].fraction&&reopened.inputs[3].fraction==.99,"CBF source type and full precision fractions survive save/reopen");
    check(!canonicalMacro(reopened).dump().empty(),"CBF recording has canonical hash data");
    check(duplicateMacroData(reopened).cbf&&renamedMacroData(reopened,"renamed CBF").inputs[0].fraction==macro.inputs[0].fraction,"duplicate and rename preserve CBF source metadata and subframe timing");
    auto changed=reopened;changed.inputs[0].fraction+=.001;
    check(canonicalMacro(changed).dump()!=canonicalMacro(reopened).dump(),"subframe changes invalidate bound FW profiles");
    auto scheduled=trialSchedule(reopened,0,{},0,false,true),integer=trialSchedule(reopened,0);
    check(scheduled[0].time==10+macro.inputs[0].fraction&&scheduled[1].time==10.875&&integer[0].time==10&&integer[1].time==10,"CBF and non-CBF modes can play either source using their respective timing route");
    auto linked=trialSchedule(reopened,0,0,.05,true,true);
    check(linked[0].time==scheduled[0].time+.05&&linked[1].time==scheduled[1].time+.05,"a late linked CBF probe keeps both offsets even with a sub-frame hold");
    auto earlierLinked=trialSchedule(reopened,0,0,-.05,true,true);
    check(earlierLinked[0].time==scheduled[0].time-.05&&earlierLinked[1].time==scheduled[1].time-.05,"early linked shifts preserve both original event fractions");
    check(horizonTime(reopened,0,true)==20.25&&horizonTime(reopened,1,true)==20.25&&horizonTime(reopened,0,false)==20,"CBF survival horizons retain the next click's subframe instant");
    auto bounds=intervals(reopened,10,true,29);
    check(std::abs(scheduled[0].time+bounds[0].right-(scheduled[2].time-2))<1e-12&&std::abs(scheduled[1].time+bounds[1].left-(scheduled[0].time+1))<1e-12,"CBF click uses second-next minus two; release retains previous plus one, with fractional times intact");
    check(bounds[0].right>0&&bounds[1].left>0,"late click extension does not manufacture a legal +0 interval for a sub-frame-close release");
    check(bounds.back().right>=0,"an event in the last fractional tick remains within recording bounds");
    Recorder recorder;recorder.macro=reopened;recorder.rewind();recorder.enter(10);
    recorder.add(reopened.inputs[0]);recorder.add(reopened.inputs[1]);recorder.enter(11);recorder.finish(12,false);
    check(recorder.macro.cbf&&recorder.macro.inputs.size()==2&&recorder.macro.inputs[1].fraction==.875,"practice rerecording overwrites old fractional events without losing new same-tick events");
    Recorder multi;multi.macro.first=100;multi.enter(100);multi.settle(104);
    check(multi.macro.last==104,"a native multi-step CBF update retains all elapsed no-input ticks");
    multi.rewind();multi.enter(100);auto last=event(103,true);multi.add(last);multi.settle(104);
    check(multi.macro.inputs.size()==1&&multi.macro.inputs[0].frame==103,"settling a multi-step update does not erase its newly recorded final-tick input");
    multi.rewind();multi.settle(104);check(multi.macro.inputs.size()==1,"stopping immediately after checkpoint rewind does not erase an input before the checkpoint");
    ReferencePath reference;PlayerCenters center;reference.add(20,center);center.position[0].y=5;reference.add(20.25,center);
    check(reference.at(horizonTime(reopened,0,true))->position[0].y==5,"endpoint path checks can use the exact CBF horizon before its input executes");
    macro.inputs[1].fraction=.01;check(!validate(macro).empty(),"out-of-order same-frame CBF events are rejected");
    Macro ordinary;ordinary.last=30;ordinary.inputs={event(10,true)};
    check(!encodeMacro(ordinary).contains("cbf-recorded")&&!encodeMacro(ordinary)["events"][0].contains("frame-fraction"),"ordinary v3 identity is unchanged");
}
void optimizeFailureRegression(){
    std::vector<int> reported{0,0,0,0,0,0,0,0,0,4,5,4,4,7,5,5,0,0,0,0,0};
    auto best=accurateCalc(reported,10);
    check(best.left==-1&&best.right==5&&best.f1==7&&best.f2==4&&optimizationCenter(reported,10)==2,"recovered optimize #6 R selects [-1,+5], (7,4), midpoint +2");
    for(int x=best.left;x<=best.right;++x)check(reported[x+10]>0,"a chosen interval must contain no zero R row");
    Macro macro;macro.last=100;macro.inputs={event(20,true),event(50,false),event(80,true)};
    auto bounds=intervals(macro,3);InputPair pair{0,1,2,80};
    check(earliestPartnerFrame(macro,pair,bounds)==47,"first-only preflight ends before the earliest legal partner input, not its original time");
    IntegerPlan prefix(bounds[0],3,false);
    while(auto x=prefix.next())prefix.accept(*x>-2&&*x<3);
    std::vector<int> mask;for(auto outcome:prefix.outcomes)mask.push_back(survives(outcome)?1:0);
    AccuratePlan conditional(bounds[0],bounds[1],3,mask);
    while(auto probe=conditional.next()){
        auto [x,y]=*probe;check(mask[x+3],"dead first-only rows never run a second-input search");
        conditional.accept(y==-x);
    }
    check(conditional.r[0]==0&&conditional.r[1]==0&&conditional.r[6]==0,"unrescuable prefixes become zero rows");
    check(conditional.r[5]==1,"a failed y=0 is not enough to reject x=+2 when an earlier partner can rescue it");
    check(attemptOutcome({},false,27302,27302)==true&&attemptOutcome({},true,27312,32865)==false,"survival at the pair horizon does not promise survival ten ticks later");
}
void completePlayerFieldsRegression(){
    std::uintptr_t badArrayBits=0xc3737805000005ULL,restoredBits=0;
    void* unknown=nullptr;std::memcpy(&unknown,&badArrayBits,sizeof(unknown));
    TrialOpaqueValue<void*> opaque;opaque.capture(unknown);unknown=nullptr;opaque.restore(unknown);
    std::memcpy(&restoredBits,&unknown,sizeof(restoredBits));
    check(restoredBits==badArrayBits,"crash-pattern unknown field is preserved without CCArray::count or refcount calls");
    struct Player {
#define FWC_SCALAR(name) double name{};
        FWC_TRIAL_MOTION_FIELDS(FWC_SCALAR)
#undef FWC_SCALAR
    } player;
    int count=0;
#define FWC_INITIALIZE(name) player.name=++count;
    FWC_TRIAL_MOTION_FIELDS(FWC_INITIALIZE)
#undef FWC_INITIALIZE
    check(count==234&&PlayerStateFieldCount==234,"the complete Windows snapshot contains all 234 selected player fields");
    TrialMotion<Player> snapshot;snapshot.capture(&player);
#define FWC_PERTURB(name) player.name=-player.name;
    FWC_TRIAL_MOTION_FIELDS(FWC_PERTURB)
#undef FWC_PERTURB
    snapshot.restore(&player);int expected=0;
#define FWC_VERIFY(name) check(player.name==++expected,"every player field is independently restored");
    FWC_TRIAL_MOTION_FIELDS(FWC_VERIFY)
#undef FWC_VERIFY
    check(snapshot.firstDifference(&player).empty(),"restored value fields match the captured state");
    player.m_robotAnimation2Enabled=9999;check(snapshot.firstDifference(&player)=="m_robotAnimation2Enabled","diagnostics identify an omitted/corrupted animation flag");
    struct Animated:Player {std::string m_currentRobotAnimation="jump";} animated;
    TrialMotion<Animated> animation;animation.capture(&animated);animated.m_currentRobotAnimation="idle";
    check(animation.firstDifference(&animated)=="m_currentRobotAnimation","animation string differences are checked by value");
    animation.restore(&animated);check(animated.m_currentRobotAnimation=="jump","animation strings are restored independently of mutable native caches");
}
void shiftedHorizonAndRecovery(){
    Macro m;m.first=0;m.last=120;m.inputs={{20,true},{40,false},{80,true},{100,false}};
    check(horizonTime(m,0,false,-5)==75&&horizonTime(m,0,false,5)==80,"fast click checks the earlier original/shifted next-click time");
    check(horizonTime(m,1,false,-5)==75,"fast release uses the same earlier endpoint rule");
    check(horizonTime(m,3,false,-5)==120,"a virtual successor does not shift the recorded end");
    m.inputs[2].fraction=.375;
    check(horizonTime(m,0,true,-.125)==80.25,"CBF preserves the complete fractional horizon without rounding");
    check(horizonTime(m,0,true,.5)==80.375,"late CBF input retains the original earlier horizon");
    InputPair pair{0,1,2,80};
    check(pairHorizon(m,pair,-3)==77&&pairHorizon(m,pair,3)==80,"accurate/optimize shifts c3's cutoff by c2's y");
    pair.third.reset();pair.until=120;check(pairHorizon(m,pair,-3)==120,"a virtual c3 keeps the recorded tail boundary");
    std::vector<ScheduledInput> schedule{{20,0},{80.25,2},{81,3}};
    addEndpointMarker(schedule,80.25,0);
    check(schedule.size()==4&&schedule[1].endpoint&&schedule[1].time==80.25&&!schedule[2].endpoint,"CBF endpoint marker precedes an actual same-time input");
    int realInputs=0,markers=0;for(auto const& event:schedule){if(event.endpoint){++markers;break;}++realInputs;}
    check(realInputs==1&&markers==1,"the fractional cutoff causes no synthetic gameplay input or later original input");
    auto size=schedule.size();addEndpointMarker(schedule,82,0);check(schedule.size()==size,"integer cutoffs use settled physics boundaries without markers");
    RecoveryBudget retries;
    check(retries.next("fast:4")==RecoveryBudget::Rebuild,"first divergence rebuilds this input's checkpoint from origin");
    check(retries.next("fast:4")==RecoveryBudget::OriginTrials,"a still-bad checkpoint switches this input to origin-prefix trials");
    check(retries.next("fast:4")==RecoveryBudget::Stop,"an inconsistent original route cannot retry forever");
    check(retries.next("accurate:4")==RecoveryBudget::Rebuild&&retries.next("fast:5")==RecoveryBudget::Rebuild,"filter/pair domains and subsequent inputs have independent recovery budgets");
    struct Layer {
        struct State {
#define FWC_STATE_TEST(name) double name{};
            FWC_GAME_STATE_FIELDS(FWC_STATE_TEST)
#undef FWC_STATE_TEST
        } m_gameState;
        std::array<float,2000> m_varianceValues{};
        std::uint64_t m_recordSeed=42,m_randomSeed=17,m_replayRandSeed=23;
        int m_currentStep=480;
        std::vector<int> nativeWorkingSet{4,5};
    } layer;
    int sequence=0;
#define FWC_STATE_INIT(name) layer.m_gameState.name=++sequence;
    FWC_GAME_STATE_FIELDS(FWC_STATE_INIT)
#undef FWC_STATE_INIT
    layer.m_varianceValues[1999]=.75f;TrialLayer<Layer> saved;saved.capture(&layer);
#define FWC_STATE_CHANGE(name) layer.m_gameState.name=-layer.m_gameState.name;
    FWC_GAME_STATE_FIELDS(FWC_STATE_CHANGE)
#undef FWC_STATE_CHANGE
    layer.m_varianceValues.fill(0);layer.m_recordSeed=0;layer.m_randomSeed=99;layer.m_replayRandSeed=100;layer.m_currentStep=2160;layer.nativeWorkingSet={8,9};saved.restore(&layer);
    int expected=0;
#define FWC_STATE_VERIFY(name) check(layer.m_gameState.name==++expected,"every game-state field is independently restored, including portal, dual and clock state");
    FWC_GAME_STATE_FIELDS(FWC_STATE_VERIFY)
#undef FWC_STATE_VERIFY
    check(expected==159,"every distinct Windows GJGameState field is covered exactly once");
    check(layer.m_varianceValues[1999]==.75f&&layer.m_recordSeed==42&&layer.m_randomSeed==17&&layer.m_replayRandSeed==23&&layer.m_currentStep==480,"level snapshot restores the whole variance table, seeds and step counter");
    check(layer.nativeWorkingSet==std::vector<int>({8,9}),"native rebuilt scene/collision pointer lists are never overwritten");
    struct RichState:Layer::State {std::map<int,int> m_activatedObjectIDs;std::vector<int> m_dynamicMoveActions;};
    RichState state;state.m_activatedObjectIDs={{12,1}};state.m_dynamicMoveActions={7,8};
    TrialGameState<RichState> stateSnapshot;stateSnapshot.capture(state);
    state.m_activatedObjectIDs[12]=99;state.m_dynamicMoveActions.clear();stateSnapshot.restore(state);
    check(state.m_activatedObjectIDs.at(12)==1&&state.m_dynamicMoveActions==std::vector<int>({7,8}),"game-state maps and action vectors are independent copies, not mutable aliases");
}
void sameTickCbfReferenceRegression(){
    Macro macro;macro.name="same-tick tap";macro.level="level";macro.last=15000;
    macro.inputs={event(0,false),event(143,true),event(158,false),event(14158,true),event(14158,false),event(14190,true),event(14200,false)};
    auto original=encodeMacro(macro).dump();
    check(validate(macro).empty(),"same-tick native click/release is a valid recording, not corrupt input data");
    auto effective=intervals(macro,15,false,29);
    check(!effective[0].effective&&effective[4].effective,"reset-time unheld release is ineffective while a same-tick held release is effective");
    std::vector<Bounds> plan;
    for(std::size_t i=0;i<macro.inputs.size();++i){
        auto domain=referenceDomain(macro,i,false,29);domain.effective=effective[i].effective;
        plan.push_back(plannedReferenceBounds(domain,0,15));
    }
    check(plan[1].left<=0&&plan[1].right>=0&&plan[4].left==1,"a later unresolved same-tick release does not invalidate earlier measurement preparation");
    auto domain=referenceDomain(macro,4,false,29);domain.effective=true;
    bool rejected=false;try{referenceBounds(domain,0,15);}catch(...){rejected=true;}
    check(rejected,"an unresolved +0 is not falsely accepted as a legal measured reference");
    CbfReferenceSearch search(domain);auto reference=search.next();
    check(reference==1&&search.next()==2,"same-tick release tries legal positive references in the normal bounded search order");
    auto shifted=referenceBounds(domain,*reference,15);
    check(shifted.left==0&&shifted.right==15&&shifted.effective,"resolved reference retains one-frame clearance and clips its own F range");
    auto baseline=trialSchedule(macro,0,{},0,false,true);
    check(baseline[3].time==14158&&baseline[4].time==14158,"ordinary playback retains both source events and their exact same-tick order");
    auto newBounds=intervals(macro,15,true);
    check(newBounds[0].effective&&newBounds[4].left==-15&&newBounds[4].right==15&&trialTimingLegal(macro,4,0,false,true),"CBF can measure same-tick events around their actual recorded baseline");
    std::vector<double> centers(macro.inputs.size());centers[4]=*reference;
    auto schedule=trialSchedule(macro,0,4,0,false,true,centers);
    check(schedule[3].time==14158&&schedule[4].time==14159&&schedule[5].time==14190,"measurement changes only the selected reference and retains earlier macro times");
    check(trialTimingLegal(macro,4,0,false,true,centers)&&holdingBefore(macro,14159,centers)[0][0],"the new checkpoint starts holding before the rescheduled release is accepted");
    auto fromCheckpoint=trialSchedule(macro,14159,4,0,false,true,centers);
    check(fromCheckpoint.front().index==4&&fromCheckpoint.front().time==14159,"checkpoint replay does not discard a reference event whose source frame was earlier");
    Profile profile;profile.solverVersion=29;profile.hash="source";profile.level=macro.level;profile.config={15,true,true};profile.pathDistance=120;
    profile.results.resize(macro.inputs.size());for(std::size_t i=0;i<profile.results.size();++i)profile.results[i].index=i;
    auto empty=decodeProfile(encodeProfile(profile,macro),macro,"source");
    check(empty.results.size()==macro.inputs.size(),"an empty profile with a future unresolved +0 remains loadable");
    profile.results[4].referenceOffset=1;
    auto pending=decodeProfile(encodeProfile(profile,macro),macro,"source");
    check(!pending.results[4].complete&&pending.results[4].referenceOffset==1,"a verified reference can resume separately from its unfinished measurement");
    auto& result=profile.results[4];result.complete=true;result.outcomes.assign(31,Outside);
    for(int f=0;f<=15;++f)result.outcomes[f+15]=f<=2?Alive:Dead;
    result.windows={{0,2,2,false,false,true}};
    auto loaded=decodeProfile(encodeProfile(profile,macro),macro,"source");
    check(loaded.results[4].complete&&loaded.results[4].referenceOffset==1&&loaded.results[4].windows[0].width==2,"measured one-sided reference windows retain valid geometry on disk");
    auto invalid=encodeProfile(profile,macro);invalid["measurements"][0]["reference-offset"]=-1;rejected=false;
    try{decodeProfile(invalid,macro,"source");}catch(...){rejected=true;}check(rejected,"planning flexibility never bypasses invalid saved nonzero references");
    Macro redundant;redundant.last=100;redundant.inputs={event(0,false),event(0,false),event(20,true)};
    auto redundantBounds=intervals(redundant,15,false,29);
    for(std::size_t i=0;i<redundant.inputs.size();++i){auto b=plannedReferenceBounds(referenceDomain(redundant,i,false,29),0,15);if(i==0)check(b.left>b.right&&!redundantBounds[i].effective,"an ineffective event's historical empty domain cannot abort other inputs");}
    CbfReferenceSearch impossible(Bounds{1,0,1,0,true});check(!impossible.next(),"an empty legal reference interval terminates without inventing a baseline");
    check(encodeMacro(macro).dump()==original,"planning and reference recovery never edit the original same-tick macro");
}
void cbfReferenceAndClockRegression(){
    CbfFrameClock clock;bool rejected=false;
    try{clock.accepted(101,4,100.25);}catch(...){rejected=true;}check(rejected,"an unlatched fractional clock never invents an input time");
    clock.capture(120,100.);
    double nativeLastFrame=100.+6./240.; // CBF overwrote lastFrameTime while building its queue
    auto accepted=clock.accepted(nativeLastFrame,6,100.+4.25/240.);
    check(accepted.frame==124&&std::abs(accepted.fraction-.25)<1e-9,"the scheduler-latched start survives CBF's overwritten global and uses the live step count");
    clock.clear();rejected=false;try{clock.accepted(nativeLastFrame,6,100.001);}catch(...){rejected=true;}check(rejected,"a reset invalidates the old attempt's substep clock");
    CbfEventTime edge{42,0,true};check(edge.nativeBoundary&&edge.fraction==0,"a genuinely native accepted boundary is distinguishable from fractional timing");
    Bounds clipped;clipped.left=-2.5;clipped.right=3.5;clipped.lo=-2;clipped.hi=3;
    CbfReferenceSearch search(clipped);std::vector<int> probes;while(auto offset=search.next())probes.push_back(*offset);
    check(probes==std::vector<int>({1,-1,2,-2,3}),"CBF rebasing searches +1,-1,+2,-2 in legal integer order, never across a midpoint");
    Macro macro;macro.level="level";macro.last=120;macro.inputs={event(10,true),event(30,false),event(90,true)};
    auto domain=referenceDomain(macro,1,false);CbfReferenceSearch wide(domain);bool reachedTwelve=false;
    while(auto offset=wide.next())if(*offset==12){reachedTwelve=true;break;}
    check(reachedTwelve,"reference search can exceed F without crossing input midpoints");
    auto bounds=referenceBounds(domain,12,5);check(bounds.left==-5&&bounds.right==5,"the measurement F interval moves with its surviving reference");
    std::vector<double> centers{-1,12,3};
    auto schedule=trialSchedule(macro,0,1,-.5,false,true,centers);
    check(schedule[0].time==9&&schedule[1].time==41.5&&schedule[2].time==93,"later CBF trials retain prior reference corrections and apply the current relative offset once");
    check(holdingBefore(macro,35,centers)[0][0]&&!holdingBefore(macro,35)[0][0],"hot starts restore holding from corrected event times");
    check(horizonTime(macro,1,true,-2,centers)==91,"the earlier horizon uses the corrected successor time and relative probe");
    Profile profile;profile.hash="source";profile.level=macro.level;profile.config={5,true,true};profile.pathDistance=30;profile.results.resize(3);
    for(std::size_t i=0;i<3;++i)profile.results[i].index=i;
    auto& row=profile.results[1];row.complete=true;row.referenceOffset=12;row.outcomes.assign(11,Dead);row.outcomes[5]=Alive;
    row.windows={{-.75,2.4,3.15,false,false,true}};
    auto original=encodeMacro(macro).dump();auto json=matjson::Value::parse(encodeProfile(profile,macro).dump()).unwrap();
    auto loaded=decodeProfile(json,macro,"source",macro.level);
    check(loaded.results[1].referenceOffset==12&&loaded.results[1].windows[0].width==3.15,"new reference and relative windows survive a real profile serialization/reload");
    check(encodeMacro(macro).dump()==original,"finding/saving a CBF reference never rewrites the original macro");
    for(double bad:{1.5,100.}){
        auto invalid=json;invalid["measurements"][0]["reference-offset"]=bad;rejected=false;
        try{decodeProfile(invalid,macro,"source");}catch(...){rejected=true;}check(rejected,"unverified fractional corrections and corrections outside the recording are rejected");
    }
}
void optimizeSelectivePolicy(){
    constexpr int F=4;Macro macro;macro.level="level";macro.last=300;macro.finished=true;
    for(int i=0;i<12;++i){auto e=event(20*(i+1),i%2==0);e.reference=InputReference{e.frame/240.,0};macro.inputs.push_back(e);}
    auto bounds=intervals(macro,F);std::vector<Measurement> seed(12);
    for(std::size_t i=0;i<seed.size();++i){seed[i].index=i;seed[i].complete=true;seed[i].ignored=true;seed[i].display="1";}
    for(int i:{5,9}){seed[i].ignored=false;seed[i].windows={{0,3,4,false,false,true}};seed[i].display="99";}
    std::vector<bool> expected{false,false,false,true,true,true,false,true,true,true,false,false};
    for(std::size_t i=0;i<12;++i)check(optimizationChoice(macro,bounds,seed,F,i).action==(expected[i]?OptimizationAction::Measure:OptimizationAction::Skip),"optimize retains narrow inputs and only the last two raw wide inputs before each narrow input");
    auto unknown=seed;unknown[0].complete=false;
    auto choice=optimizationChoice(macro,bounds,unknown,F,0);
    check(choice.action==OptimizationAction::NeedSeed&&choice.seed==0,"the current input must be classified before it can be skipped");
    unknown=seed;unknown[1].complete=false;choice=optimizationChoice(macro,bounds,unknown,F,0);
    check(choice.action==OptimizationAction::NeedSeed&&choice.seed==1,"unknown lookahead data is not silently treated as wide");
    unknown=seed;for(int i=3;i<12;++i)unknown[i].complete=false;
    check(optimizationChoice(macro,bounds,unknown,F,0).action==OptimizationAction::Skip,"a wide input can skip after only two known-wide successors, without scanning the distant tail");
    unknown=seed;unknown[6].complete=false;choice=optimizationChoice(macro,bounds,unknown,F,5);
    check(choice.action==OptimizationAction::NeedSeed&&choice.seed==6,"narrow inputs keep the existing filtered successor search");
    auto ineffective=bounds;ineffective[4].effective=false;
    check(optimizationChoice(macro,ineffective,seed,F,3).action==OptimizationAction::Measure,"an ineffective release still occupies one raw lookahead slot before the narrow input");
    ineffective[5].effective=false;
    check(optimizationChoice(macro,ineffective,seed,F,3).action==OptimizationAction::Skip,"ineffective releases are wide and cannot qualify a distant narrow partner");
    macro.optimization=OptimizationProgress{OptimizationVersion,F,"level","source","source",0,false,{}};
    auto original=canonicalMacro(macro).dump();auto current=macro;int skipped=0,measured=0;
    for(std::size_t i=0;i<12;++i){
        if(optimizationChoice(current,bounds,seed,F,i).action==OptimizationAction::Skip){current=optimizationSkip(std::move(current));++skipped;}
        else{
            auto pair=optimizationPair(current,bounds,seed,F,i);auto candidate=optimizationCandidate(current,i,0,F);
            OptimizationStep step{i,current.inputs[i].frame,current.inputs[i].frame,pair.second,pair.third,std::vector<int>(2*F+1,2*F+1),-F,F,0};
            current=optimizationCommit(std::move(candidate),step);++measured;
        }
        current=decodeMacro(matjson::Value::parse(encodeMacro(current).dump()).unwrap());
        check(current.optimization->next==i+1&&current.optimization->steps[i].skipped==!expected[i],"skip and measured steps both resume at the exact next raw input after serialization");
    }
    check(skipped==6&&measured==6&&current.optimization->finished,"wide prefixes and trailing-wide inputs do not require fake virtual pairs");
    check(canonicalMacro(current).dump()==original,"skip and zero-offset steps preserve every source event/reference and therefore the fast cache identity");
    auto json=encodeMacro(current);
    check(json["optimization"]["validation"].as<std::string>().unwrap()=="pair-horizon-only"&&json["optimization"]["policy"].as<std::string>().unwrap()==OptimizationPolicy,"new progress explicitly records selective/local validation policy");
    auto corrupt=json;corrupt["optimization"]["steps"][0]["R"].push(1);bool rejected=false;
    try{decodeMacro(corrupt);}catch(...){rejected=true;}check(rejected,"a skipped step cannot invent an R array");
    corrupt=json;corrupt["optimization"]["steps"][0]["skipped"]=false;rejected=false;
    try{decodeMacro(corrupt);}catch(...){rejected=true;}check(rejected,"an unmeasured skipped step cannot masquerade as a measured midpoint");
    auto legacy=macro;legacy.optimization->version=2;
    check(!canResumeOptimization(decodeMacro(encodeMacro(legacy)),F,"level","source"),"old midpoint progress remains readable but cannot resume a new-boundary pass");
    auto upgraded=optimizationSkip(legacy);upgraded=decodeMacro(encodeMacro(upgraded));
    check(upgraded.optimization->version==4&&upgraded.optimization->next==1,"new skip commits write neighbour-boundary metadata");
    Macro local;local.level="level";local.last=120;local.finished=true;local.inputs={event(20,true),event(50,false),event(80,true)};
    local.optimization=OptimizationProgress{3,2,"level","source","source",0,false,{}};
    std::vector<int> r{0,0,3,3,3};auto candidate=optimizationCandidate(local,0,optimizationCenter(r,2),2);
    auto best=accurateCalc(r,2);auto committed=optimizationCommit(candidate,OptimizationStep{0,20,21,1,2,r,best.left,best.right,1});
    check(committed.inputs[0].frame==21&&committed.last==120&&committed.optimization->next==1&&!committed.optimization->finished,"a locally selected step commits without requiring later inputs or whole-level completion");
}
void independentReleaseComparison(){
    Macro macro;macro.name="comparison";macro.level="revision";macro.last=130;
    macro.inputs={event(20,true),event(50,false),event(90,true)};
    constexpr int F=10;auto bounds=intervals(macro,F);
    std::vector<int> order;for(int candidate=0;candidate<2*F;++candidate)order.push_back(releaseSearchOffset(candidate));
    check(order.front()==1&&order[1]==-1&&order[18]==10&&order.back()==-10,"independent release search visits each signed integer frame in the requested order");
    auto survivesTrial=[&](double x,double release){
        auto schedule=trialSchedule(macro,0,0,x,false,false,{},release);
        check(schedule[0].time==20+x&&schedule[1].time==50+release&&schedule[2].time==90,"independent release scheduling moves only the selected click and corresponding release");
        return std::abs(x)<=4&&std::abs(release-2*x)<=1;
    };
    auto original=[&](double x){return survivesTrial(x,0)||survivesTrial(x,x);};
    auto comparison=[&](double x){
        if(survivesTrial(x,0))return true;
        for(int release:order)if(releaseSearchLegal(macro,0,x,release,bounds)&&survivesTrial(x,release))return true;
        return false;
    };
    IntegerPlan oldPlan(bounds[0],F,true),newPlan(bounds[0],F,true);
    while(auto x=oldPlan.next())oldPlan.accept(original(*x));
    while(auto x=newPlan.next())newPlan.accept(comparison(*x));
    auto originalWindows=segments(oldPlan.outcomes,bounds[0],F),comparisonWindows=segments(newPlan.outcomes,bounds[0],F);
    check(originalWindows.size()==1&&originalWindows[0].width==3&&comparisonWindows.size()==1&&comparisonWindows[0].width==9,"new rule finds a wider conditional window without replacing the original rule");
    ContinuousPlan oldCbf(bounds[0],F),newCbf(bounds[0],F);
    while(auto x=oldCbf.next())oldCbf.accept(original(*x));
    while(auto x=newCbf.next())newCbf.accept(comparison(*x));
    check(std::abs(oldCbf.window().width-2)<.02&&std::abs(newCbf.window().width-8)<.02,"CBF compares subframe click boundaries using integer-frame release candidates");
    IntegerPlan multi(bounds[0],F,false);
    while(auto x=multi.next())multi.accept(comparison(*x)&&(*x<=-3||std::abs(*x)<=1||*x>=3));
    auto islands=segments(multi.outcomes,bounds[0],F);
    check(islands.size()==3&&islands[0].width==2&&islands[1].width==3&&islands[2].width==2,"comparison also retains exhaustive multi-window geometry when SWA is off");
    check(!releaseSearchLegal(macro,0,2,11,bounds)&&!releaseSearchLegal(macro,1,0,1,bounds),"release probes outside their own interval or for release targets are rejected");
    Macro close=macro;close.inputs[1].frame=25;auto closeBounds=intervals(close,F);
    check(!releaseSearchLegal(close,0,4,-3,closeBounds)&&releaseSearchLegal(close,0,4,0,closeBounds),"independent candidates cannot cross the shifted click and allow exactly one frame clearance");
    auto fractional=macro;fractional.inputs[0].fraction=.25;fractional.inputs[1].fraction=.75;
    auto schedule=trialSchedule(fractional,0,0,.375,false,true,{},-2.);
    check(schedule[0].time==20.625&&schedule[1].time==48.75,"CBF independent release shifts retain both recorded event fractions");
    Profile profile;profile.hash="source";profile.level=macro.level;profile.config={F,true,false,false,false,true};profile.pathDistance=120;profile.results.resize(3);
    for(std::size_t i=0;i<3;++i)profile.results[i].index=i;
    auto& row=profile.results[0];row.complete=true;row.outcomes=oldPlan.outcomes;row.windows=originalWindows;row.releaseComparison=ReleaseComparison{false,newPlan.outcomes,comparisonWindows};
    check(format(row,false)=="3"&&format(row,false,true)=="3;9","comparison labels are opt-in, starless and use a semicolon");
    check(feedbackWidth(row)==3&&visibleMeasurement(row,F),"colors, audio and visibility still use the original value");
    auto originalProfile=profile;originalProfile.config.compareRelease=false;
    check(profileFileName("source",profile.config,"revision")!=profileFileName("source",originalProfile.config,"revision"),"comparison files cannot overwrite original-only caches");
    auto stored=matjson::parse(encodeProfile(profile,macro).dump()).unwrap();auto loaded=decodeProfile(stored,macro,"source");
    check(loaded.config.compareRelease&&format(loaded.results[0],false,true)=="3;9"&&loaded.results[0].releaseComparison->outcomes==newPlan.outcomes,"both actual outcome vectors and geometries survive serialization");
    auto pending=profile;pending.results[0].releaseComparison.reset();auto resumed=decodeProfile(encodeProfile(pending,macro),macro,"source");
    check(resumed.results[0].complete&&!resumed.results[0].releaseComparison,"a completed original survives interruption before the comparison is done");
    bool rejected=false;auto invalid=stored;invalid["measurements"][0]["release-comparison"]["windows"][0]["width"]=123;
    try{decodeProfile(invalid,macro,"source");}catch(...){rejected=true;}check(rejected,"comparison windows receive the same geometry validation as originals");
    invalid=stored;invalid["release-search-comparison"]=false;rejected=false;
    try{decodeProfile(invalid,macro,"source");}catch(...){rejected=true;}check(rejected,"secondary data cannot masquerade as a standard profile");
    row.releaseComparison->ignored=true;
    check(format(row,false,true)=="3;>F"&&feedbackWidth(row)==3,"an unbounded comparison changes only the suffix");
    profile.config.cbf=true;row.windows={{-.5,.5,1,false,false,true}};row.releaseComparison=ReleaseComparison{false,newPlan.outcomes,{{-1,1,2,false,false,true}}};
    check(format(row,true,true)=="1.0;2.0","CBF comparison widths retain one decimal place without automatic stars");
}
void cbfFrameStartRegression(){
    // Trip B's stored -5 input is alive at integer2559, while -5.01953125
    // collides despite almost identical x/y. Its grounded flag is false only
    // at the exact start. CBF v1.5.0 builds a degenerate FLT_MIN substep there.
    for(double begin:{1.,125000.12345,962246.9109238,100000000.}){
        double end=begin+1./240.,timestamp=cbfPlaybackTimestamp(begin,end,0);
        auto accepted=cbfRecordedTime(2559,begin,end,1,timestamp);
        check(timestamp>begin&&timestamp<end&&accepted.frame==2559&&accepted.fraction>0,"an integer scheduled event reaches CBF strictly inside the same tick, not in its degenerate start substep");
        check(std::abs(accepted.fraction-CbfBoundaryGuard)<4e-6,"frame-start guard stays near the configured fraction across realistic QPC uptimes");
        for(double fraction:{CbfBoundaryGuard,.002,.005,.125,.5,.8897422361520504,std::nextafter(1.,0.)})
            check(cbfPlaybackTimestamp(begin,end,fraction)==std::clamp(begin+(end-begin)*fraction,begin,std::nextafter(end,begin)),"representable nonzero CBF macro/probe fractions are unchanged");
        for(double fraction:{0.,1e-12,CbfBoundaryGuard/4,CbfBoundaryGuard/2}){
            double shifted=(cbfPlaybackTimestamp(begin,end,fraction)-begin)/(end-begin);
            check(std::abs(shifted-CbfBoundaryGuard)<4e-6&&std::abs(shifted-fraction)<.00025,"the configured start band does not widen back to 1/256");
        }
    }
    auto velocity=[](double fraction){return std::round(-.216*fraction*1000)/1000;};
    check(CbfBoundaryGuard==1./16384.&&velocity(CbfBoundaryGuard)==0&&velocity(1./256.)<0,"the requested experimental guard remains in this velocity model's zero band and must not be silently widened");
    for(double left:{0.,.0001,.002,.004,.5,.9999})for(double gap:{1.,1.0001,1.25,2.}){
        double right=left+gap;
        double mappedLeft=std::floor(left)+std::max(left-std::floor(left),CbfBoundaryGuard);
        double mappedRight=std::floor(right)+std::max(right-std::floor(right),CbfBoundaryGuard);
        check(mappedRight-mappedLeft>=1-1e-12,"guarded transport preserves legal one-frame neighbour clearance");
    }
    double begin=962246.9109238,end=962246.9150904;
    check(cbfPlaybackTimestamp(begin,end,1e-12)>begin,"a nonzero fraction rounded to the clock start also avoids the degenerate substep");
    bool rejected=false;try{cbfPlaybackTimestamp(1,std::nextafter(1.,2.),0);}catch(...){rejected=true;}
    check(rejected,"an interval without an interior double timestamp is rejected rather than silently queuing its start");

    // Recorded-outcome model, not a GD physics simulation. It demonstrates
    // why more bisections cannot repair this discontinuous oracle: the
    // incorrect integer -5 alive point traps the entire early-side search.
    auto recordedOracle=[](double time){double x=time-2564;return (x>=-2.120023388848&&x<=6.298828125)||(time==std::floor(time)&&x>=-5&&x<=6.298828125);};
    Bounds bounds{-20,20,-20,20,true};ContinuousPlan old(bounds,20),guarded(bounds,20);int trials=0;
    while(auto offset=old.next())old.accept(recordedOracle(2564+*offset));
    while(auto offset=guarded.next()){
        double requested=2564+*offset,frame=std::floor(requested);
        double timestamp=cbfPlaybackTimestamp(begin,end,requested-frame);
        guarded.accept(recordedOracle(frame+(timestamp-begin)/(end-begin)));++trials;
    }
    check(std::abs(old.window().width-11.30859375)<.02,"more precision retains the incorrectly enlarged Trip B window when the integer artifact is unguarded");
    check(std::abs(guarded.window().width-8.418851513848)<=20./4096.&&trials==2+2*CbfBisectionSteps,"guarded timestamp transport avoids the recorded integer artifact with the configured bisections per side");

    Macro macro;macro.level="level";macro.last=100;macro.inputs={event(20,true),event(40,false)};
    Profile profile;profile.config={10,true,true};profile.hash="source";profile.level=macro.level;profile.pathDistance=120;
    auto stored=encodeProfile(profile,macro);
    check(stored["completion-policy"].as<std::string>().unwrap()==CompletionPolicy,"new results identify the pre-animation terminal policy");
    auto missingCompletion=stored;missingCompletion.erase("completion-policy");bool completionRejected=false;
    try{decodeProfile(missingCompletion,macro,"source");}catch(...){completionRejected=true;}
    check(completionRejected,"unchecked native-ending results cannot masquerade as the new solver");
    auto historicalEnding=profile;historicalEnding.solverVersion=28;
    auto historicalEndingJSON=encodeProfile(historicalEnding,macro);auto historicalLoaded=decodeProfile(historicalEndingJSON,macro,"source");
    check(!historicalEndingJSON.contains("completion-policy")&&!encodeProfile(historicalLoaded,macro).contains("completion-policy")&&!profileResumeIssue(historicalLoaded,profile.hash,profile.config,profile.level,120).empty(),"old ending results remain readable and editable under their original protocol without seeding the new solver");
    for(int steps=10;steps<=20;++steps){
        auto configured=profile;configured.config.bisectionSteps=steps;
        auto json=encodeProfile(configured,macro);auto decoded=decodeProfile(json,macro,"source");
        check(decoded.config==configured.config&&json["cbf-boundary-guard"].as<double>().unwrap()==cbfBoundaryGuard(steps),"profile precision and its derived guard survive a round trip");
        check(profileResumeIssue(decoded,profile.hash,configured.config,profile.level,120).empty(),"matching precision supports hot start");
        auto other=configured.config;other.bisectionSteps=steps==20?10:steps+1;
        check(!profileResumeIssue(decoded,profile.hash,other,profile.level,120).empty()&&profileFileName("source",other,profile.level)!=profileFileName("source",decoded.config,profile.level),"different precision cannot share a hot start or overwrite its cache");
        json["cbf-boundary-guard"]=cbfBoundaryGuard(steps)*2;bool bad=false;
        try{decodeProfile(json,macro,"source");}catch(...){bad=true;}check(bad,"mismatched guard metadata cannot masquerade as a configured-precision profile");
    }
    check(stored["cbf-bisection-steps"].as<int>().unwrap()==16,"CBF profiles record the default sixteen bisections per boundary");
    auto wrongPrecision=stored;wrongPrecision["cbf-bisection-steps"]=21;rejected=false;
    try{decodeProfile(wrongPrecision,macro,"source");}catch(...){rejected=true;}check(rejected,"different CBF bisection precision cannot seed the current profile");
    auto missingGuard=stored;missingGuard.erase("cbf-boundary-guard");rejected=false;
    try{decodeProfile(missingGuard,macro,"source");}catch(...){rejected=true;}check(rejected,"configurable precision profiles require the derived guard metadata");
    for(int solver:{24,25,26,27}){
        auto historical=profile;historical.solverVersion=solver;
        auto json=encodeProfile(historical,macro);auto decoded=decodeProfile(json,macro,"source");
        auto edited=encodeProfile(decoded,macro);
        check(decoded.config.bisectionSteps==12&&edited["cbf-bisection-steps"].as<int>().unwrap()==12&&!edited.contains("cbf-boundary-guard"),"historical twelve-step profiles retain their original precision when edited");
        check(edited["cbf-timestamp-policy"].as<std::string>().unwrap()==cbfTimestampPolicyForSolver(solver),"historical guard policies are preserved instead of adopting the current formula");
        check(profileFileName("source",decoded.config,macro.level,4,solver).find("-b12")==std::string::npos,"saving historical labels preserves the old filename without a precision suffix");
    }
    auto previousPrecision=profile;previousPrecision.solverVersion=22;auto previousPrecisionJSON=encodeProfile(previousPrecision,macro);
    auto previousLoaded=decodeProfile(previousPrecisionJSON,macro,"source");
    check(!previousPrecisionJSON.contains("cbf-bisection-steps")&&previousLoaded.solverVersion==22&&!profileResumeIssue(previousLoaded,profile.hash,profile.config,profile.level,120).empty(),"ten-bisection solver22 profiles remain loadable without mixing them with new measurements");
    auto sixteen=profile;sixteen.solverVersion=23;auto sixteenJSON=encodeProfile(sixteen,macro);
    auto loadedSixteen=decodeProfile(sixteenJSON,macro,"source");
    check(sixteenJSON["cbf-bisection-steps"].as<int>().unwrap()==16&&encodeProfile(loadedSixteen,macro)["cbf-bisection-steps"].as<int>().unwrap()==16,"historical solver23 data retains sixteen-step metadata when loaded and edited");
    check(!profileResumeIssue(loadedSixteen,profile.hash,profile.config,profile.level,120).empty(),"historical files do not silently seed configurable-precision measurements");
    check(stored["cbf-timestamp-policy"].as<std::string>().unwrap()==CbfTimestampPolicy&&decodeProfile(stored,macro,"source").solverVersion==SolverVersion,"current CBF profiles serialize and validate their timestamp protocol");
    check(stored["cbf-clock-policy"].as<std::string>().unwrap()==CbfClockPolicy,"current profiles record the corrected outer CBF scheduler ordering");
    check(stored["trial-integrity-policy"].as<std::string>().unwrap()==TrialIntegrityPolicy,"profiles record passive same-prefix and accepted-command integrity checks");
    check(stored["checkpoint-rotation-policy"].as<std::string>().unwrap()==CheckpointRotationPolicy,"current results identify the dash sprite/action checkpoint protocol");
    check(stored["cbf-resume-policy"].as<std::string>().unwrap()==CbfResumePolicy,"CBF profiles record focus-aware priming semantics");
    auto previousResume=profile;previousResume.solverVersion=21;auto previousResumeJSON=encodeProfile(previousResume,macro);
    check(!previousResumeJSON.contains("cbf-resume-policy")&&decodeProfile(previousResumeJSON,macro,"source").solverVersion==21,"historical foreground-only CBF profiles remain readable under their own protocol");
    auto missingResume=stored;missingResume.erase("cbf-resume-policy");rejected=false;
    try{decodeProfile(missingResume,macro,"source");}catch(...){rejected=true;}check(rejected,"current CBF profiles cannot omit the resume protocol");
    auto oldDash=profile;oldDash.solverVersion=20;auto oldDashJSON=encodeProfile(oldDash,macro);
    check(!oldDashJSON.contains("checkpoint-rotation-policy")&&decodeProfile(oldDashJSON,macro,"source").solverVersion==20,"old player-only snapshots remain displayable without seeding dash-corrected measurements");
    auto incompleteDash=stored;incompleteDash.erase("checkpoint-rotation-policy");rejected=false;
    try{decodeProfile(incompleteDash,macro,"source");}catch(...){rejected=true;}check(rejected,"a current profile cannot omit the dash action phase protocol");
    auto unchecked=stored;unchecked.erase("trial-integrity-policy");rejected=false;
    try{decodeProfile(unchecked,macro,"source");}catch(...){rejected=true;}check(rejected,"missing integrity protocol cannot masquerade as a checked solver20 result");
    auto previous=profile;previous.solverVersion=19;auto previousJSON=encodeProfile(previous,macro);
    check(!previousJSON.contains("trial-integrity-policy")&&decodeProfile(previousJSON,macro,"source").solverVersion==19,"solver19 results remain available for historical display");
    auto wrongClock=stored;wrongClock["cbf-clock-policy"]="unordered";rejected=false;
    try{decodeProfile(wrongClock,macro,"source");}catch(...){rejected=true;}check(rejected,"an unordered CBF clock cannot seed the corrected scheduler protocol");
    auto oldTransport=profile;oldTransport.solverVersion=18;
    auto oldTransportJSON=encodeProfile(oldTransport,macro);
    check(!oldTransportJSON.contains("cbf-clock-policy")&&decodeProfile(oldTransportJSON,macro,"source").solverVersion==18,"historical timestamp-guard results still decode without claiming corrected scheduler ordering");
    stored.erase("cbf-timestamp-policy");rejected=false;
    try{decodeProfile(stored,macro,"source");}catch(...){rejected=true;}check(rejected,"missing timestamp policy cannot reuse an old unguarded CBF cache");
    profile.solverVersion=17;
    auto historic=encodeProfile(profile,macro);
    check(!historic.contains("cbf-timestamp-policy")&&decodeProfile(historic,macro,"source").solverVersion==17,"historical unguarded CBF results remain readable under their own semantics");
    auto line=matjson::makeObject({{"event","trace"},{"nested",matjson::makeObject({{"macro","Trip B"}})}}).dump(matjson::NO_INDENTATION);
    check(line.find('\n')==std::string::npos&&matjson::parse(line).isOk(),"each new JSONL diagnostic record occupies one parseable line");
}
void optimizeReferenceRecovery(){
    Bounds full{-20,20,-20,20,true};OptimizeReferenceSearch search(full,10);std::vector<int> order;
    while(auto offset=search.next()){
        check(search.next()==offset,"a root/checkpoint retry retains the pending optimize reference");
        order.push_back(*offset);search.reject();
    }
    check(order.size()==41&&order[0]==0&&order[1]==-1&&order[2]==1&&order[39]==-20&&order[40]==20,"optimize searches 0,-1,+1 through both +/-2F endpoints exactly once");
    OptimizeReferenceSearch clipped(Bounds{-2,1,-2,1,true},10);order.clear();
    while(auto offset=clipped.next()){order.push_back(*offset);clipped.reject();}
    check(order==std::vector<int>({0,-1,1,-2}),"optimize reference order respects asymmetric legal bounds");
    OptimizeReferenceSearch maximum(Bounds{-240,240,-240,240,true},120);int attempts=0;
    while(maximum.next()){++attempts;maximum.reject();}check(attempts==481,"F=120 supports reference offsets +/-240 without expanding the ordinary F limit");
    Macro macro;macro.level="level";macro.last=300;macro.finished=true;
    macro.inputs={event(20,true),event(50,false),event(90,true),event(150,false),event(190,true),event(230,false)};
    for(auto& input:macro.inputs)input.reference=InputReference{input.frame/240.,1.};
    macro.optimization=OptimizationProgress{OptimizationVersion,10,"level","source","source",0,false,{}};
    std::vector<int> r(21);r[10]=r[11]=r[12]=5;
    auto candidate=optimizationCandidate(macro,0,1,10);
    macro=optimizationCommit(std::move(candidate),OptimizationStep{0,20,21,1,2,r,0,2,1});macro.optimization->workingHash="first-commit";
    check(canResumeOptimization(macro,10,"level","first-commit"),"current frontier can resume into reference recovery");
    auto bounds=optimizationReferenceBounds(macro,3,10);OptimizeReferenceSearch oracle(bounds,10);std::optional<int> survivor;
    while(auto offset=oracle.next()){if(*offset==-15){survivor=offset;break;}oracle.reject();}
    check(survivor==-15,"reference search reaches a surviving timing outside the old +/-F interval");
    auto adopted=optimizationRebase(macro,3,*survivor,false);adopted.optimization->workingHash="adopted";
    check(adopted.inputs[0].frame==21&&adopted.inputs[3].frame==135&&adopted.optimization->next==1&&adopted.optimization->steps.size()==1,"rebasing a future fast-filter input preserves earlier optimized timings and the processed frontier");
    auto normal=intervals(adopted,10);check(adopted.inputs[3].frame+normal[3].lo==125,"after adoption the checkpoint moves to the new reference minus F");
    auto reloaded=decodeMacro(matjson::parse(encodeMacro(adopted).dump()).unwrap());
    check(reloaded.optimization==adopted.optimization&&canResumeOptimization(reloaded,10,"level","adopted"),"adopted reference and unchanged frontier survive interruption before calc(R)");
    auto again=optimizationRebase(reloaded,3,2,false);again.optimization->workingHash="second-reference";
    again=decodeMacro(encodeMacro(again));check(again.inputs[3].frame==137&&again.optimization->rebases.size()==2,"consecutive reference changes retain a validated frame history");
    again=optimizationSkip(std::move(again));again=optimizationSkip(std::move(again));
    auto optimized=optimizationCandidate(again,3,1,10);
    optimized=optimizationCommit(std::move(optimized),OptimizationStep{3,137,138,4,5,r,0,2,1});
    auto linked=optimizationRebase(optimized,4,-15,true);linked.optimization->workingHash="linked-reference";
    auto saved=encodeMacro(linked);auto linkedReload=decodeMacro(matjson::parse(saved.dump()).unwrap());
    check(linkedReload.inputs[4].frame==175&&linkedReload.inputs[5].frame==215&&linkedReload.optimization->next==4&&linkedReload.optimization->rebases.back().release==5,"a survivor requiring fast's linked release preserves both actual event changes without marking either optimized");
    check(linkedReload.optimization->steps[3].before==137&&linkedReload.optimization->steps[3].after==138,"calc offsets stay relative to the adopted baseline rather than undoing it");
    auto zero=optimizationRebase(macro,3,0,false);
    check(canonicalMacro(zero).dump()==canonicalMacro(macro).dump()&&zero.optimization->next==macro.optimization->next,"a successful fresh-origin +0 preserves physical identity and still records the baseline adoption");
    auto nearPrevious=macro;nearPrevious.inputs[2].frame=145;
    auto closeAdopted=optimizationRebase(nearPrevious,3,-3,false);auto closeBounds=intervals(closeAdopted,10);
    check(closeAdopted.inputs[3].frame+closeBounds[3].lo==137,"the new checkpoint is placed a full F before the adopted reference");
    bool rejected=false;try{optimizationRebase(macro,3,21,false);}catch(...){rejected=true;}check(rejected,"no optimize reference may exceed +/-2F");
    auto packed=optimizationRebase(nearPrevious,3,-6,false);
    check(packed.inputs[2].frame==144&&packed.inputs[3].frame==144,"a widened reference packs previous crossed inputs in order");
    rejected=false;try{optimizationRebase(macro,0,1,false);}catch(...){rejected=true;}check(rejected,"baseline recovery cannot rewrite a previously processed input");
    auto broken=saved;auto& last=broken["optimization"]["reference-rebases"][2];last["release"]["after"]=216;rejected=false;
    try{decodeMacro(broken);}catch(...){rejected=true;}check(rejected,"linked release history must retain exactly the adopted click offset");
    broken=saved;broken["optimization"]["reference-rebases"][1]["before"]=134;rejected=false;
    try{decodeMacro(broken);}catch(...){rejected=true;}check(rejected,"inconsistent consecutive reference histories cannot hot-start");
}
void loadedProfileResume(){
    Macro macro;macro.level="same-level";macro.last=200;macro.inputs={event(20,true),event(50,false),event(90,true)};
    Profile saved;saved.hash="same-macro";saved.level=macro.level;saved.config={3,true,false};saved.pathDistance=120;saved.results.resize(3);
    for(std::size_t i=0;i<saved.results.size();++i){auto& row=saved.results[i];row.index=i;row.complete=true;row.outcomes.assign(7,Dead);row.outcomes[3]=Alive;row.windows={{0,0,1,false,false,true}};}
    saved.results[1]=Measurement{};saved.results[1].index=1;auto loaded=decodeProfile(matjson::parse(encodeProfile(saved,macro).dump()).unwrap(),macro,saved.hash);
    check(profileResumeIssue(loaded,saved.hash,saved.config,macro.level,120).empty(),"compatible partial profiles can resume missing windows");
    check(loaded.results[0].complete&&!loaded.results[1].complete&&loaded.results[2].complete,"loaded partial data retains completed windows around the missing input");
    auto cleared=saved;cleared.results.clear();
    check(profileResumeIssue(cleared,saved.hash,saved.config,macro.level,120).empty(),"an empty compatible profile is valid hot-start data");
    check(!profileResumeIssue(loaded,saved.hash,saved.config,macro.level,30).empty()&&loaded.pathDistance==120,"distance mismatch is explicit and never rewrites the saved or selected distance");
    check(!profileResumeIssue(loaded,saved.hash,saved.config,"edited-level",120).empty(),"edited level geometry cannot silently hot-start old measurements");
    check(!profileResumeIssue(loaded,"different-macro",saved.config,macro.level,120).empty(),"a changed macro is distinguished from missing results");
    auto other=saved.config;other.cbf=true;
    check(!profileResumeIssue(loaded,saved.hash,other,macro.level,120).empty(),"a changed measurement route needs its own cache");
    auto historic=loaded;historic.solverVersion=13;
    check(!profileResumeIssue(historic,saved.hash,saved.config,macro.level,120).empty(),"historical solver data is display-only rather than silently discarded after explicit Load");
    auto accurate=loaded;accurate.config.accurate=true;accurate.accurateVersion=3;
    check(!profileResumeIssue(accurate,saved.hash,accurate.config,macro.level,120).empty(),"historical accurate algorithms cannot masquerade as resumable current pairs");
    accurate.accurateVersion=4;
    check(profileResumeIssue(accurate,saved.hash,accurate.config,macro.level,120).empty(),"explicitly loaded current accurate data can request pair hot start");
    auto comparison=loaded;comparison.config.compareRelease=true;
    check(profileResumeIssue(comparison,saved.hash,comparison.config,macro.level,120).empty()&&!comparison.results[0].releaseComparison,"missing comparison passes do not discard completed primary results");
}
void progressiveReplayAndLabels(){
    {
        ReplayFeedback pulse;
        check(pulse.opacity()==0,"replay feedback starts hidden");
        pulse.show(3);check(pulse.opacity()==1&&pulse.frames==3,"a reached window lights the current feedback immediately");
        check(pulse.showsMilliseconds(3)&&!pulse.showsMilliseconds(2.99),"milliseconds use an inclusive frame threshold without hiding the frames pulse");
        pulse.advance(.5);check(pulse.opacity()>0&&pulse.opacity()<1,"the same value fades after its brief highlight");
        pulse.show(7.25);check(pulse.frames==7.25&&pulse.age==0&&pulse.opacity()==1,"a newer window replaces the old value and restarts its highlight");
        check(!pulse.showsMilliseconds(3)&&pulse.opacity()==1,"an above-threshold pulse itself does not qualify for millisecond feedback");
        pulse.show(2.994);check(!pulse.showsMilliseconds(2.99),"threshold compares the unrounded FW rather than a rounded display label");
        pulse.show(2.99);check(pulse.showsMilliseconds(2.994),"threshold settings are quantized to two decimal places");
        ReplayFeedback thirty,sixty;thirty.show(5);sixty.show(5);
        for(int i=0;i<15;++i)thirty.advance(1./30);
        for(int i=0;i<30;++i)sixty.advance(1./60);
        check(std::abs(thirty.opacity()-sixty.opacity())<1e-12,"30 and 60 FPS fade by display time rather than physics tick count");
        pulse.advance(2);check(pulse.opacity()==0&&!pulse.showsMilliseconds(120),"both feedback rows disappear after their fade");
        pulse.clear();check(!pulse.frames&&pulse.opacity()==0,"respawn/practice exit/new Replay can clear feedback completely");
        pulse.show(0);check(pulse.showsMilliseconds(0),"zero-width CBF windows can show their 0.00 ms feedback at threshold zero");
        check(formatDecimal(3,2)+" frames"=="3.00 frames"&&formatDecimal(3*1000./TPS,2)+" ms"=="12.50 ms","fixed feedback uses exact 240Hz frame-to-millisecond conversion with units");
        check(replayMillisecondsLabel(3)=="12.50 ms (~80.00 fp)"&&replayMillisecondsLabel(6)=="25.00 ms (~40.00 fp)","ms feedback appends 240/FW with the requested fp unit");
        check(replayMillisecondsLabel(2.5)=="10.42 ms (~96.00 fp)","fractional FW conversions both use the original unrounded value");
        check(replayMillisecondsLabel(0)=="0.00 ms (~inf fp)","zero-width feedback safely formats an unbounded reciprocal");
    }
    {
        ReplayFeedbackLines lines;lines.show(3,3);lines.advance(.4);
        auto oldMsAge=lines.msPulse.age,oldMsOpacity=lines.msPulse.opacity();
        lines.show(7.25,3);
        check(lines.framePulse.frames==7.25&&lines.framePulse.opacity()==1,"every reached FW replaces and relights the frames row");
        check(lines.msPulse.frames==3&&lines.msPulse.age==oldMsAge&&lines.msPulse.opacity()==oldMsOpacity,"an above-threshold FW leaves the prior ms text and fade progress unchanged");
        check(formatDecimal(*lines.msPulse.frames*1000./TPS,2)=="12.50","the ms row keeps its own last qualifying FW instead of converting the newest frames row");
        check(replayMillisecondsLabel(*lines.msPulse.frames)=="12.50 ms (~80.00 fp)","the retained fp suffix belongs to the retained ms value, independent of newer frames feedback");
        lines.advance(.2);
        check(lines.msPulse.age>lines.framePulse.age&&lines.msPulse.opacity()<lines.framePulse.opacity(),"the two rows fade on independent timelines");
        lines.show(2.5,3);
        check(lines.msPulse.frames==2.5&&lines.msPulse.age==0&&lines.msPulse.opacity()==1,"a new qualifying FW replaces and relights the ms row immediately");
        lines.advance(2);lines.show(8,3);
        check(lines.framePulse.opacity()==1&&lines.msPulse.opacity()==0,"later nonqualifying windows cannot revive an expired ms value");
        lines.clear();
        check(!lines.framePulse.frames&&!lines.msPulse.frames&&lines.framePulse.opacity()==0&&lines.msPulse.opacity()==0,"Replay lifecycle clearing resets both independent feedback rows");
    }
    std::vector<Measurement> rows(3);
    for(std::size_t i=0;i<rows.size();++i){rows[i].index=i;rows[i].complete=true;rows[i].windows={{-1,1,3,false,false,true}};}
    ReplayStatistics progress;progress.reset(rows.size());
    check(!progress.reached(0)&&!progress.reached(1)&&!progress.reached(2)&&!progress.reached(99),"a fresh Replay exposes no marker, including invalid indices");
    progress.visit(0,rows,10);
    check(progress.reached(0)&&!progress.reached(1)&&!progress.reached(2),"reaching one macro input reveals only that input");
    progress.visit(2,rows,10);progress.visit(2,rows,10);
    check(progress.reached(0)&&!progress.reached(1)&&progress.reached(2)&&progress.counts[3]==2,"reveal state handles checkpoint starts and repeated callbacks without pre-revealing skipped inputs");
    {
        Macro segment;segment.finished=false;segment.last=200;
        Config source{10,true,true};
        auto finished=progress.snapshot(source);
        // A segment Replay has reached its own recorded end even though the
        // recording did not complete the level. Preserve the reached counts.
        check(!segment.finished&&finished.counts[3]==2&&finished.config.cbf,"partial-level replay results can be retained without a level-completion flag");
        auto live=progress;live.reset(0);source.radius=3;source.cbf=false;
        check(finished.counts[3]==2&&finished.config.radius==10&&finished.config.cbf,"changing macros/profiles and resetting live counters cannot change retained replay counts or grouping");
        live.reset(rows.size());
        check(live.counts[3]==0&&finished.counts[3]==2,"a new Replay has independent zeroed counts");
    }
    progress.reset(rows.size());check(!progress.reached(0)&&!progress.reached(2),"retry/restarting Replay clears the revealed set");
    Measurement label;label.complete=true;label.windows={{-8,-7,2,false,false,false},{-1,1,3,false,false,true}};
    check(format(label,false)=="2+3"&&feedbackWidth(label)==3,"automatic labels omit stars without changing the stored original window used for feedback");
    label.display="2+4*";
    check(validDisplay(label.display)&&format(label,false)=="2+4*"&&feedbackWidth(label)==4,"manual stars remain editable, visible and meaningful");
    label.display.clear();label.windows={{0,9.9970703125,9.9970703125,false,false,true}};
    check(format(label,true)=="10.0","raw 9.9970703125 formats to one decimal with a trailing zero");
    label.windows[0].right=label.windows[0].width=10.49;
    check(format(label,true)=="10.5"&&!visibleMeasurement(label,10),"10.49 rounds to 10.5 while raw F10 eligibility stays unchanged");
    for(auto [width,expected]:std::vector<std::pair<double,std::string>>{{10.9879302978515625,"11.0"},{2.9880523681640625,"3.0"},{2.25,"2.3"},{2.35,"2.4"},{.499,"0.5"}}){
        label.windows[0].right=label.windows[0].width=width;
        check(format(label,true)==expected,"automatic CBF labels use decimal half-up rounding");
    }
    check(feedbackWidth(label)==.499&&histogramBucket(*feedbackWidth(label))==0,"one-decimal display never double-rounds feedback or statistics");
    label.display="2.99*";check(format(label,true)=="2.99*","manually edited numeric labels retain their exact spelling");
    label.customLabel="custom 2.99";check(markerLabel(label,true)=="custom 2.99","custom text is not automatically reformatted");
    ContinuousPlan binary(Bounds{-10,10,-10,10,true},10);
    while(auto offset=binary.next())binary.accept(*offset>=-5.378&&*offset<=4.621);
    check(std::abs(binary.window().width-9.999)<=10./4096.,"twelve bisections retain their expected numerical precision");
}
void alignmentGridRegression(){
    {
        struct Manager {int* m_levelEditorLayer=nullptr;};
        int editor=1,other=2;Manager manager{&editor};
        bool primed=false;int actions=0,physics=0,commands=0;
        auto buildQueue=[&]{if(manager.m_levelEditorLayer){primed=false;return;}primed=true;};
        buildQueue();check(!primed,"CBF's retained-editor gate reproduces the captured pre-bisection priming failure");
        {CbfGameplayContext livePlay(&manager,true);buildQueue();}
        check(primed&&manager.m_levelEditorLayer==&editor&&actions==0&&physics==0&&commands==0,"queue-only priming succeeds in the live gameplay context without consuming physics, inputs or actions");
        {
            CbfGameplayContext editorOnly(&manager,false);
            check(manager.m_levelEditorLayer==&editor,"ordinary editor/native/replay calls retain their editor context");
        }
        try{
            CbfGameplayContext livePlay(&manager,true);
            check(manager.m_levelEditorLayer==nullptr,"controlled live CBF gameplay can build its queue despite a retained editor reference");
            {CbfGameplayContext nested(&manager,true);check(!manager.m_levelEditorLayer,"nested delta calls keep a consistent gameplay context");}
            check(!manager.m_levelEditorLayer,"nested restoration does not expose the editor before the outer CBF call returns");
            throw std::runtime_error("test unwind");
        }catch(std::runtime_error const&){}
        check(manager.m_levelEditorLayer==&editor,"editor ownership is restored even when the delta call throws");
        {CbfGameplayContext active(&manager,true);manager.m_levelEditorLayer=&other;}
        check(manager.m_levelEditorLayer==&other,"a replacement editor is not overwritten during context cleanup");
        Macro local;local.first=22054;local.last=22229;local.inputs={event(22054,false),event(22087,true),event(22098,false)};
        auto origin=alignmentOriginFrame(local.first,22054,true);
        check(origin==22054&&alignmentFirstClick(local,origin)==1&&local.inputs[1].frame-origin==33,"captured PPF76 StartPos is the experiment origin with a 33-frame lead-in");
        check(alignmentOriginFrame(14996,14996,true)==14996&&alignmentOriginFrame(0,0,false)==0,"mid-level and original frame-zero recordings retain their own origin");
        local.first=0;local.inputs.insert(local.inputs.begin(),event(143,true));
        check(alignmentOriginFrame(0,22054,true)==22054&&alignmentFirstClick(local,22054)==2,"a full macro at StartPos skips clicks before the local experiment origin");
        check(!alignmentFirstClick(local,local.last),"an origin beyond the macro has no fabricated first click");
        for(int i=0;i<AlignmentSamples;++i){
            auto time=double(origin)+alignmentPhase(i);
            auto begin=i?time+32:time+33;
            check(std::abs(substepFraction(22087,begin)-(i?1-alignmentPhase(i):0))<4e-12,"StartPos-local input fractions follow the same phase grid as frame zero");
        }
    }
    {
        // Captured phase .25: the -3.75 probe clicks at exactly185.25,
        // before the outer CBF update. The -2.8125 probe has not clicked yet.
        PrefixScope scope{"alignment-boundary",123,1,true};
        std::vector<ScheduledInput> boundary{{0,0},{185.25,1},{210,2}},later{{0,0},{186.1875,1},{210,2}};
        IntegrityPlayers ground{};ground[0]={true,240.50064086914062,105,0,0,0,1};
        auto jumped=ground;jumped[0].vy=11.18;jumped[0].flags=24;
        PrefixAudit audit;
        check(!audit.observe(scope,boundary,PrefixStage::BeforeCbfUpdate,185.25,jumped),"store the captured post-boundary-click witness");
        check(!audit.observe(scope,later,PrefixStage::BeforeCbfUpdate,185.25,ground),"a dispatched boundary click must not share history with a future click");
        auto wrong=jumped;wrong[0].vy+=1;
        check(audit.observe(scope,boundary,PrefixStage::BeforeCbfUpdate,185.25,wrong).has_value(),"boundary classification still rejects genuine same-history velocity drift");
        check(causalPrefix(boundary,PrefixStage::FrameStart,185.25,1)==causalPrefix(later,PrefixStage::FrameStart,185.25,1),"FrameStart precedes boundary dispatch and excludes equal-time commands");
        check(causalPrefix(boundary,PrefixStage::BeforeInput,185.25,1)==causalPrefix(later,PrefixStage::BeforeInput,186.1875,1),"BeforeInput still excludes the target itself");
        std::vector<ScheduledInput> ties{{100,0},{100,1},{100,2,true},{101,3}};
        check(causalPrefix(ties,PrefixStage::BeforeCbfUpdate,100,0)==std::vector<CausalInput>{{0,100,InputPhase::TickStart},{1,100,InputPhase::TickStart}},"outer CBF update includes every dispatched same-time click/release, excluding endpoint markers");
        check(causalPrefix(ties,PrefixStage::FrameStart,100,0).empty(),"integer phase-zero boundaries also exclude pending inputs at FrameStart");
        check(causalPrefix(ties,PrefixStage::BeforeInput,100,1)==std::vector<CausalInput>{{0,100,InputPhase::TickStart}},"same-time BeforeInput includes only earlier queue entries");
    }
    {
        PrefixScope scope{"alignment-source",123,1,true};
        std::vector<ScheduledInput> base{{0,0},{189,1},{210,2}},shifted{{0,0},{186.1875,1},{210,2}},linked{{0,0},{186.1875,1},{207.1875,2}};
        IntegrityPlayers ground{};ground[0]={true,241.7209930419922,105,0,0,0,1};
        auto jumped=ground;jumped[0].y=105.00628662109375;jumped[0].vy=11.179;jumped[0].flags=24;
        for(auto stage:{PrefixStage::FrameStart,PrefixStage::BeforeCbfUpdate}){
            PrefixAudit old;old.observe(scope,base,stage,186,ground);
            check(old.observe(scope,shifted,stage,186,jumped).has_value(),"captured .19-phase failure is reproduced by truncating the observation time");
            PrefixAudit fixed;fixed.observe(scope,base,stage,186.19,ground);
            check(!fixed.observe(scope,shifted,stage,186.19,jumped),"at f186.19 the f186.1875 click is already executed and has its own causal history");
            check(!fixed.observe(scope,linked,stage,186.19,jumped),"moving a future release does not change an already identical history");
            auto wrong=jumped;wrong[0].vy+=1;
            check(fixed.observe(scope,linked,stage,186.19,wrong).has_value(),"genuine same-prefix velocity drift is still rejected");
        }
    }
    {
        Macro macro;macro.level="linked";macro.first=0;macro.last=500;macro.inputs={event(189,true),event(210,false),event(376,true)};
        auto solo=trialSchedule(macro,0,0,-2.8125,false,true),linked=trialSchedule(macro,0,0,-2.8125,true,true);
        check(sameScheduleBefore(solo,linked,190.19),"a death before either release has identical whole-step history and needs no linked rerun");
        check(!sameScheduleBefore(solo,linked,211),"a release shift that can influence the failed attempt still requires its own test");
        auto marked=solo;addEndpointMarker(marked,200.25,0);
        check(sameScheduleBefore(solo,marked,205),"judgment-only markers do not count as changed button commands");
    }
    check(cbfBoundaryClockMatches(20,5,5+1./240,20,5,5+1./240,1),"boundary dispatch validates the captured start after CBF has advanced its live lastFrameTime");
    check(!cbfBoundaryClockMatches(20,5,5+1./240,20,5+1./240,5+1./240,1)&&!cbfBoundaryClockMatches(20,5,5+1./240,20,5,5+1./240,2),"a changed prefix clock or multiple native steps cannot execute a boundary command");
    std::map<int,int> histogram;
    for(int sample=0;sample<AlignmentSamples;++sample){
        double phase=alignmentPhase(sample);
        check(phase>=0&&phase<1,"100 alignment phases span a single tick without duplicating the endpoint");
        double origin=1000,anchor=origin+phase;
        check(checkpointBoundary(anchor,0)==1000,"ordinary checkpoints round fractional candidates earlier");
        for(int tick=0;tick<100;++tick){
            double begin=anchor+tick,event=begin+.375;
            check(std::abs(substepFraction(event,begin)-.375)<1e-9,"timestamp fractions are relative to the restored shifted grid, including after .5 frame");
            check(substepFraction(begin,begin)==0,"exact boundaries are recognized without adding timestamp guard time");
        }
        auto schedule=std::vector<ScheduledInput>{};
        addEndpointMarker(schedule,1020,0,phase);
        check(schedule.empty()==(sample==0),"integer macro horizons require substep endpoints on shifted collision grids");
        auto bounds=Bounds{-10,10,-10,10,true};ContinuousPlan plan(bounds,10);
        while(auto offset=plan.next())plan.accept(*offset>=-2.25&&*offset<=2.25);
        ++histogram[alignmentDisplayKey(plan.window().width)];
    }
    check(histogram.size()==1&&histogram.begin()->second==100,"100 phase results are grouped by rounded display widths without discarding raw samples");
    check(alignmentPhase(0)==0&&alignmentPhase(99)==.99&&checkpointBoundary(9.999999,5)==9&&checkpointBoundary(2,5)==5,"origin phase and floor/clamp checkpoint bounds are exact");
    check(alignmentDisplayKey(2.25)==23&&alignmentDisplayKey(2.249)==22,"alignment histogram uses decimal half-up rounding");
    bool rejected=false;try{substepFraction(2,1);}catch(...){rejected=true;}check(rejected,"events at interval end belong to the following physics tick");
    auto shortFraction=substepFraction(1000.02,1000,.03);check(std::abs(shortFraction-2./3)<1e-8,"partial prefix timestamps use its actual shorter QPC interval");
    Macro macro;macro.level="test";macro.last=100;macro.inputs={event(20,true),event(21,false)};
    Profile old;old.config={10,true,true};old.hash="hash";old.level=macro.level;old.solverVersion=24;
    auto stored=encodeProfile(old,macro);check(stored["cbf-timestamp-policy"].as<std::string>().unwrap()==LegacyCbfTimestampPolicy,"editing old solver24 profiles preserves their guarded-timestamp policy");
    check(decodeProfile(stored,macro,"hash").solverVersion==24,"old results remain readable under their original clock semantics");
    old.solverVersion=25;auto previous=encodeProfile(old,macro);
    check(!previous.contains("endpoint-reference-policy")&&decodeProfile(previous,macro,"hash").solverVersion==25,"historical exact-endpoint solver25 data stays readable without interpolation metadata");
    previous["solver-version"]=26;rejected=false;try{decodeProfile(previous,macro,"hash");}catch(...){rejected=true;}check(rejected,"exact-endpoint data cannot silently masquerade as interpolated-reference solver26 data");
    auto forged=stored;forged["solver-version"]=25;rejected=false;try{decodeProfile(forged,macro,"hash");}catch(...){rejected=true;}check(rejected,"old guarded outcomes cannot masquerade as new boundary-dispatch measurements");
    AttemptEvidence completion;completion.completion=true;
    check(attemptOutcome(completion,false,35,100)==true,"a successful last-click finish need not advance a frozen level clock to the recorded tail");
    completion.collision=true;check(attemptOutcome(completion,false,35,100)==false,"collision in the terminal tick still beats completion evidence");
}
void configurableMarkerPrecision(){
    Macro macro;macro.level="precision-revision";macro.first=0;macro.last=100;macro.inputs={event(20,true),event(50,false)};
    Profile profile;profile.hash="precision-source";profile.level=macro.level;profile.config={20,true,true};profile.results.resize(2);
    for(std::size_t i=0;i<2;++i){auto& value=profile.results[i];value.index=i;value.complete=true;value.windows={{0,10.9879302978515625,10.9879302978515625,false,false,true}};}
    auto const savedData=encodeProfile(profile,macro).dump();
    auto markers=windowMarkers(profile,macro);
    check(markerDisplay(markers[0],false,2)=="10.99"&&markerDisplay(markers[0],false,1)=="11.0","scene precision reads raw values instead of rounding a previous label");
    check(format(profile.results[0],true,false,2)=="10.99","Windows always requests its own fixed two-decimal format");
    check(markers[0].width==10.9879302978515625&&encodeProfile(profile,macro).dump()==savedData,"display precision never changes measured data or feedback widths");
    profile.results[0].windows={{0,.499,.499,false,false,true}};
    markers=windowMarkers(profile,macro);check(markerDisplay(markers[0],false,2)=="0.50"&&histogramBucket(*markers[0].width)==0,"two-decimal labels do not double-round colors and statistics");
    profile.config.cbf=false;
    profile.results[0].windows={{0,3,4,false,false,true},{5,6,2,false,false,false}};
    markers=windowMarkers(profile,macro);
    check(markerDisplay(markers[0],false,1)=="4+2"&&markerDisplay(markers[0],false,2)=="4+2","Fast ignores marker precision");
    profile.config.accurate=true;profile.results[0].accurateWidth=4;
    markers=windowMarkers(profile,macro);check(markerDisplay(markers[0],false,2)=="4.00"&&markerDisplay(markers[0],false,1)=="4.0","integer accurate widths obey the marker precision setting too");
    profile.results[0].accurateWidth.reset();profile.config.accurate=false;profile.config.cbf=true;
    profile.results[0].windows={{0,1.234,1.234,true,false,true},{2,4.345,2.345,false,false,false}};
    profile.results[0].releaseComparison=ReleaseComparison{false,{},{{0,3.456,3.456,false,false,true}}};
    markers=windowMarkers(profile,macro);
    check(markerDisplay(markers[0],true,2)==">1.23+2.35;3.46"&&markerDisplay(markers[0],true,1)==">1.2+2.3;3.5","both multi-window and comparison labels select the requested precision");
    profile.results[0].display="2.99*";profile.results[1].customLabel="123 custom text";
    markers=windowMarkers(profile,macro);check(markerDisplay(markers[0],false,1)=="2.99*"&&markerDisplay(markers[0],false,2)=="2.99*"&&markerDisplay(markers[1],false,1)=="123 custom text","manual numeric and Text labels remain exactly as entered");
    WindowOverlay legacy{"editor:precision",profile.level,profileFileName(profile.hash,profile.config,profile.level),markers};
    for(auto& marker:legacy.markers){marker.oneDecimalLabel.clear();marker.oneDecimalComparisonLabel.clear();}
    auto reopened=decodeWindowOverlay(encodeWindowOverlay(legacy),legacy.levelKey);
    check(upgradeOverlayLabels(reopened,encodeProfile(profile,macro))&&markerDisplay(reopened.markers[0],true,2)=="2.99*;3.46"&&markerDisplay(reopened.markers[1],true,2)=="123 custom text","legacy editor caches regenerate numeric variants from source profiles without rewriting custom labels");
    check(decodeWindowOverlay(encodeWindowOverlay(reopened),legacy.levelKey)==reopened,"both scene precision variants survive editor cache serialization");
    auto wrong=encodeProfile(profile,macro);wrong["macro-sha256"]="other";auto before=legacy;
    check(!upgradeOverlayLabels(legacy,wrong)&&legacy==before,"another macro cannot rewrite an editor cache's precision labels");
    profile.results.clear();profile.solverVersion=26;auto prior=encodeProfile(profile,macro);
    check(prior["cbf-timestamp-policy"].as<std::string>().unwrap()==PriorBoundaryCbfTimestampPolicy&&decodeProfile(prior,macro,profile.hash).solverVersion==26,"old 1/256 profiles retain their original timestamp metadata when read and edited");
}
int main(int argc,char** argv){try{
    {
        Macro segment;segment.level="recording-origin";segment.first=40;segment.last=80;
        segment.inputs={event(52,true),event(60,false)};
        auto legacy=canonicalMacro(segment).dump();
        check(canonicalMacro(decodeMacro(encodeMacro(segment))).dump()==legacy,"legacy recordings keep their canonical identity");
        segment.origin=RecordingOrigin{RecordingOrigin::Kind::StartPos,{40,40./240.,120,105,0},120,105,12345,.0001};
        auto legacyOrigin=encodeMacro(segment);
        check(encodeMacro(decodeMacro(legacyOrigin)).dump()==legacyOrigin.dump(),"legacy origins keep their original encoding");
        segment.origin->levelSeeds=LevelSeeds{123,456,789};
        segment.draws[72]={{42,1234567},{46,9999}};
        segment.draws[12]={{-1,UINT64_MAX}};
        auto randomReplay=decodeMacro(encodeMacro(segment));
        check(randomReplay.origin->levelSeeds==segment.origin->levelSeeds&&randomReplay.draws==segment.draws,"trigger draws and origin RNG survive saving");
        TriggerTape tape{{7,{{-1,11},{45,22},{45,33}}},{9,{{41,77},{52,88}}}};
        auto cursor=drawsBefore(tape,40);
        check(nextDraw(tape,cursor,7)==22&&nextDraw(tape,cursor,9)==77,"independent triggers can be reordered after a shifted input");
        auto anchor=cursor;
        check(nextDraw(tape,cursor,7)==33&&!nextDraw(tape,cursor,7),"same tick draws retain their order");
        cursor=anchor;
        check(nextDraw(tape,cursor,7)==33,"another trial at the same checkpoint reproduces the draw");
        truncateDraws(tape,anchor);
        check(tape[7].size()==2&&tape[9].size()==1&&tape[7].front().seed==11,"rewind removes the abandoned branch and keeps initial draws");
        auto identity=canonicalMacro(segment).dump();
        segment.recordEnd=RecordingBoundary{80,80./240.,180,115,-.2};
        segment.checkpoints={{45,45./240.,130,105,0},{67,67./240.,160,110,2}};
        auto restored=decodeMacro(encodeMacro(segment));
        check(restored.checkpoints.size()==2&&restored.checkpoints.back().frame==67&&restored.checkpoints.front().x==130,
              "resume uses the last user checkpoint, not the later stop position");
        auto broken=restored;
        broken.checkpoints.back().frame=45;
        broken.checkpoints.back().time=45./240.;
        check(!validate(broken).empty(),"duplicate checkpoint times cannot be replayed");
        broken.checkpoints.clear();
        for(int i=0;i<=50;++i)broken.checkpoints.push_back({40+i,(40+i)/240.,0,0,0});
        broken.last=90;broken.recordEnd.reset();
        check(!validate(broken).empty(),"reject more than fifty recording checkpoints");
        broken.checkpoints.pop_back();
        check(validate(broken).empty(),"fifty ordered checkpoints are accepted");
        check(restored.origin&&restored.origin->seed==12345&&restored.origin->state.frame==40&&restored.recordEnd&&restored.recordEnd->frame==80,
            "native recordings persist their origin and exact exclusive stop boundary");
        check(canonicalMacro(restored).dump()==identity&&identity!=legacy,"the initial state identifies a recording while its stop witness does not invalidate results");
        Recorder recording;recording.macro=restored;
        recording.enter(80);recording.add(event(80,true));recording.finish(81,false);
        check(recording.macro.inputs.size()==3&&recording.macro.inputs[1].frame==60&&recording.macro.inputs[2].frame==80,
            "continuing at the exclusive boundary keeps the entire recording prefix");
        restored.recordEnd->frame=59;
        check(!validate(restored).empty(),"reject a stop witness inconsistent with saved input bounds");
        Profile profile;profile.config.radius=10;
        Measurement skipped;skipped.complete=true;skipped.ignored=true;profile.results.push_back(skipped);
        check(windowMarkers(profile,segment).empty(),"wide skips remain hidden by default");
        auto visible=windowMarkers(profile,segment,true);
        check(visible.size()==1&&visible[0].wide&&visible[0].label==">10"&&!visible[0].width,"wide skips display a lower bound without inventing a measured width");
        WindowOverlay overlay{"editor:wide","revision","profile",visible};
        check(decodeWindowOverlay(encodeWindowOverlay(overlay),overlay.levelKey)==overlay,"editor overlays remember which markers follow Show >F");
    }
    {
        // Eclipse permits Frame Stepper and CBF to share a toggle key. The
        // simulated external key changes the live setting, not our task mode.
        std::map<std::string,bool> switches{{"soft-toggle",true},{"click-on-steps",true},{"precision-fix",false},{"physics-bypass",false}};
        int writes=0;
        auto read=[&](char const* key){return switches.at(key);};
        auto write=[&](char const* key,bool value){switches.at(key)=value;++writes;};
        for(int attempt=0;attempt<2;++attempt){
            switches["soft-toggle"]=false;
            auto originalSteps=switches["click-on-steps"],originalPrecision=switches["precision-fix"];
            check(guardCbfMode(false,true,read,write)==1&&switches["soft-toggle"],"shared external hotkey cannot enable CBF in native Record or Replay");
            check(switches["click-on-steps"]==originalSteps&&switches["precision-fix"]==originalPrecision,"native task protection preserves unrelated CBF options");
            check(guardCbfMode(false,true,read,write)==0,"unchanged input modes cause no setting writes or toggle callbacks");
        }
        switches={{"soft-toggle",true},{"click-on-steps",true},{"precision-fix",false},{"physics-bypass",true}};
        check(guardCbfMode(true,true,read,write)==4&&!switches["soft-toggle"]&&!switches["click-on-steps"]&&switches["precision-fix"]&&!switches["physics-bypass"],"CBF measurement keeps its verified continuous physics configuration after external switches");
        check(guardCbfMode(false,false,read,write)==1&&switches["soft-toggle"],"temporary native seed phase remains native even inside a CBF measurement");
        switches.erase("physics-bypass");
        check(guardCbfMode(false,false,read,write)==0,"CBF builds without a physics-bypass option are never queried for it");
        check(writes==7,"repair only mismatches instead of repeatedly rearming CBF on every tick");
    }
    configurableMarkerPrecision();
    {
        Macro native;native.level="policy";native.first=0;native.last=50;native.inputs={event(10,true),event(20,false)};
        Macro cbf=native;cbf.version=4;cbf.cbf=true;cbf.inputs[0].fraction=.375;
        auto archived=encodeMacro(cbf).dump();
        for(Config const& mode:{Config{10,true,false},Config{10,true,true},Config{10,true,false,true},Config{10,true,false,false,true}}){
            check(!recordingUsesCbf(mode),"Record stays native even when selected measurement uses CBF");
            check(!executionUsesCbf(true,mode,native)&&!executionUsesCbf(true,mode,cbf),"Replay never enables CBF under the native-source policy");
            check(executionUsesCbf(false,mode,native)==mode.cbf,"native source policy does not disable CBF measurement modes");
            check(macroSourceActive(native)&&!macroSourceActive(cbf),"CBF source macros cannot run through any selected mode");
        }
        check(encodeMacro(cbf).dump()==archived&&decodeMacro(encodeMacro(cbf)).inputs[0].fraction==.375,"archived CBF data and fractional codec remain intact, without implicit conversion");
    }
    alignmentGridRegression();
    if(argc==3&&std::string(argv[1])=="--audit-cbf-trace")return auditRecordedCbfTrace(argv[2]);
    dashRotationCheckpoint();trialIntegrityRegression();cbfFocusResumeRegression();ppfFinalPrefixRecovery();
    progressiveReplayAndLabels();
    cbfFrameStartRegression();
    sameTickCbfReferenceRegression();
    loadedProfileResume();
    optimizeReferenceRecovery();
    independentReleaseComparison();
    neighbourBoundaries();
    packedInputOrder();
    editorWindowPresentation();
    if(argc==3&&std::string(argv[1])=="--audit-cbf-reference-plan"){
        auto macro=decodeMacro(testJSONFile(argv[2]));auto plan=intervals(macro,15,macro.cbf);
        int unresolved=0;
        for(std::size_t i=0;i<plan.size();++i){
            auto domain=referenceDomain(macro,i,macro.cbf);domain.effective=plan[i].effective;
            auto prepared=plannedReferenceBounds(domain,0,15);
            if(!domain.effective||(domain.left<=0&&domain.right>=0))continue;
            CbfReferenceSearch search(domain);auto candidate=search.next();++unresolved;
            std::cout<<"Input #"<<i+1<<" f"<<macro.inputs[i].frame<<" "<<(macro.inputs[i].down?"click":"release")<<" source +0 outside ["<<domain.left<<","<<domain.right<<"], first legal reference "<<(candidate?std::to_string(*candidate):"none")<<"; deferred until input is reached\n";
            check(prepared.left>0||prepared.right<0,"unresolved plans retain their real bounds");
        }
        std::cout<<"Prepared "<<macro.inputs.size()<<" inputs; "<<unresolved<<" effective references need local resolution. Source file was read only.\n";return 0;
    }
    if(argc==4&&std::string(argv[1])=="--decode-profile"){
        auto json=testJSONFile(argv[3]);auto macro=decodeMacro(testJSONFile(argv[2]));
        auto result=decodeProfile(json,macro,json["macro-sha256"].as<std::string>().unwrap());
        std::cout<<"Decoded "<<std::count_if(result.results.begin(),result.results.end(),[](auto const& r){return r.complete;})<<" completed inputs\n";return 0;
    }
    if(argc==3&&std::string(argv[1])=="--canonical-macro"){
        std::cout<<canonicalMacro(decodeMacro(testJSONFile(argv[2]))).dump();return 0;
    }
    if(argc==3&&std::string(argv[1])=="--validate-macro"){
        auto original=testJSONFile(argv[2]);auto decoded=decodeMacro(original);
        check(encodeMacro(decoded).dump()==original.dump(),"existing canonical macro encoding is unchanged");
        std::cout<<"Validated exact legacy macro round trip: "<<decoded.inputs.size()<<" events\n";return 0;
    }
    if(argc==4&&std::string(argv[1])=="--validate-profile"){validateSavedProfile(argv[2],argv[3]);return 0;}
    if(argc==4&&std::string(argv[1])=="--verify-import-samples"){verifyImportedSamples(argv[2],argv[3]);return 0;}
    if(argc==5&&std::string(argv[1])=="--convert-import"){
        std::cout<<encodeMacro(importReplayFile(argv[2],argv[3],argv[4])).dump(2)<<'\n';return 0;
    }
    {
        check(physicsBypassKey("Physics Bypass")&&physicsBypassKey("global.tpsbypass.toggle")&&
            physicsBypassKey("enable-tps_bypass")&&physicsBypassKey("physicsBypassEnabled"),"recognize bypass switches");
        check(!physicsBypassKey("FPS Bypass")&&!physicsBypassKey("physics-bypass-hotkey")&&
            !physicsBypassKey("show TPS bypass")&&!physicsBypassKey("TPS"),"leave unrelated switches intact");
        PhysicsBypass session;
        bool a=true,b=false;
        session.add({"a",[&]{return a;},[&](bool v){a=v;}});
        session.add({"b",[&]{return b;},[&](bool v){b=v;}});
        check(session.enforce().empty()&&!a&&!b,"disable all active bypasses");
        b=true;
        check(session.enforce().empty()&&!a&&!b,"undo mid-task changes without resnapshotting");
        check(session.restore().empty()&&a&&!b,"restore each provider's prior state");
        a=false;
        check(session.restore().empty()&&!a,"repeated cleanup leaves later user edits alone");
        session.add({"locked",[]{return true;},[](bool){}});
        check(session.enforce()=="locked","report providers which refuse the change");
        session.restore();
    }
    macroImportRegression();
    boundaries();oracle();recording();recordingAutosave();continuous();cbfFreshCheckpointRegression();cbfCheckpointDiagnostics();legacyPair();delayedCompletionRegression();attemptRegression();revisionIsolation();visualAndAudioFeedback();sceneLifecycle();pausedGameplay();accurateAlgorithm();checkpointOrderRegression();boundedCheckpointLifecycle();checkpointDashRegression();extendedTrialIsolation();exactPlayerCheckpoint();accurateFastDomains();conditionalSearch();pairJSONRoundtrip();groupedStatistics();trialIsolation();macroTiming();optimizeAlgorithm();optimizeCommittedPrefix();endpointPathRegression();profilePersistenceRegression();cbfRecordingRegression();optimizeFailureRegression();completePlayerFieldsRegression();shiftedHorizonAndRecovery();cbfReferenceAndClockRegression();optimizeSelectivePolicy();std::cout<<"All FWC core tests passed\n";
}catch(std::exception const& e){std::cerr<<e.what()<<'\n';return EXIT_FAILURE;}}
