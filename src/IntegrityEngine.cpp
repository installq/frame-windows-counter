#include "GeodeFiles.hpp"
#include "Engine.hpp"
#include <chrono>
#include <Geode/utils/string.hpp>
using namespace geode::prelude;
namespace fwc {
IntegrityPlayers Engine::integrityPlayers() const{
    IntegrityPlayers state;
    for(int i=0;i<2;++i)if(auto* player=i?layer->m_player2:layer->m_player1){
        auto& sample=state[i];sample.active=i==0||layer->m_gameState.m_isDualMode;
        if(!sample.active)continue;
        auto position=player->getPosition();sample.x=position.x;sample.y=position.y;sample.vy=player->m_yVelocity;sample.rotationX=player->getRotationX();sample.rotationY=player->getRotationY();
        auto held=player->m_holdingButtons.find(1);
        bool flags[]{player->m_isOnGround,player->m_isOnSlope,player->m_isDashing,held!=player->m_holdingButtons.end()&&held->second,player->m_jumpBuffered,player->m_isUpsideDown,player->m_isShip,player->m_isBird,player->m_isBall,player->m_isDart,player->m_isRobot,player->m_isSpider,player->m_isSwing,player->m_touchingRings&&player->m_touchingRings->count()!=0};
        for(std::size_t bit=0;bit<std::size(flags);++bit)if(flags[bit])sample.flags|=1u<<bit;
    }
    return state;
}
bool Engine::auditPrefix(PrefixStage stage,double time){
    if(!running||m_phase==Phase::Advance||m_rebuilding||!m_anchor.checkpoint||m_input>=macro.inputs.size())return true;
    if(stage!=PrefixStage::BeforeInput){
        double target=inputTime(macro.inputs[m_input],m_cbfEnabled)+m_offset;
        if(m_cbfEnabled&&!m_cbfCenters.empty())target+=m_cbfCenters[m_input];
        if(std::abs(time-(std::floor(target-physicsPhase())+physicsPhase()))>1)return true;
    }
    // Zero denotes the current input's fresh-origin family, independent of
    // native checkpoint addresses being recreated between physical probes.
    auto checkpoint=m_originTrialsKey==recoveryKey()?std::uintptr_t(0):reinterpret_cast<std::uintptr_t>(m_anchor.checkpoint);
    PrefixScope scope{profile.hash,checkpoint,m_input,m_cbfEnabled};
    auto difference=m_prefixAudit.observe(scope,m_schedule,stage,time,integrityPlayers());
    if(!difference)return true;
    auto player=[](IntegrityPlayer const& p){return matjson::makeObject({{"active",p.active},{"x",p.x},{"y",p.y},{"vy",p.vy},{"rotation-x",p.rotationX},{"rotation-y",p.rotationY},{"flags",p.flags}});};
    auto details=matjson::makeObject({{"stage",int(stage)},{"time",time},{"field",difference->field},{"player",difference->player+1},{"expected",player(difference->expected)},{"actual",player(difference->actual)}});
    auto history=matjson::Value::array();
    for(auto const& [index,when,phase]:causalPrefix(m_schedule,stage,time,m_input,m_cbfEnabled))
        history.push(matjson::makeObject({{"index",index},{"time",when},{"phase",phaseName(phase)}}));
    details["executed-prefix"]=history;
    return rejectTrialIntegrity(fmt::format("Same macro/checkpoint/input prefix changed at f{} P{} ({})",time,difference->player+1,difference->field),details);
}
bool Engine::rejectTrialIntegrity(std::string const& reason,matjson::Value const& details){
    if(pending())return false;
    auto diagnostic=matjson::makeObject({{"event","trial-integrity-failure"},{"version",Mod::get()->getVersion().toVString()},{"macro",macro.name},{"macro-hash",profile.hash},{"input-number",m_input+1},{"anchor",m_anchor.frame},{"frame",frame()},{"offset",m_offset},{"variant",m_variant},{"reason",reason},{"details",details}});
    diagnostic["phase"]=int(m_phase);diagnostic["tick-frame"]=m_tickFrame;
    diagnostic["physics-time"]=physicsTime();diagnostic["alignment-phase"]=physicsPhase();
    diagnostic["player1"]=cbfPlayerState(layer->m_player1);diagnostic["player2"]=cbfPlayerState(layer->m_player2);
    if(m_cbfEnabled)if(auto native=m_cbfRecording.runtime()){
        diagnostic["cbf-clock"]=matjson::makeObject({{"expected-begin",m_cbfClockBegin},{"expected-end",m_cbfClockEnd},{"native-begin",native->begin},{"native-end",native->end},{"captured-begin",native->capturedBegin},{"captured-frame",native->capturedFrame},{"timestamp",native->timestamp},{"steps",native->steps},{"mid-step",native->substep}});
    }
    if(m_cbfEnabled)if(auto native=m_cbfRecording.runtime()){
        diagnostic["cbf-clock"]["native-frame-primed"]=native->framePrimed;
        diagnostic["cbf-clock"]["native-splitting-enabled"]=native->splittingEnabled;
        diagnostic["cbf-clock"]["focused"]=GetFocus()!=nullptr;
    }
    writeCbfTrace(diagnostic);
    // Even with verbose logging off, preserve the exact invalid evidence.
    std::error_code error;auto directory=Mod::get()->getSaveDir().toStdPath().unwrap()/"diagnostics";fs::create_directories(directory,error);
    if(!error){
        auto stamp=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        auto path=directory/fmt::format("integrity-{}.json",stamp);
        std::ofstream file(path,std::ios::binary|std::ios::trunc);file<<diagnostic.dump()<<'\n';
        if(file)log::error("FWC invalid trial #{}: {}; details {}",m_input+1,reason,fwc::pathText(path));
    }
    if(running){m_integrityFailure=true;requestRecovery("Trial integrity: "+reason);}
    else{status="Replay integrity: "+reason;m_action=Action::AuditFailed;}
    return false;
}
bool Engine::auditCbfFrameClock(){
    if(!m_cbfEnabled)return true;
    auto native=m_cbfRecording.runtime();
    if(native&&cbfSameClock(native->begin,m_cbfClockBegin)&&cbfSameClock(native->end,m_cbfClockEnd))return true;
    auto details=matjson::makeObject({{"expected-begin",m_cbfClockBegin},{"expected-end",m_cbfClockEnd}});
    if(native){details["native-begin"]=native->begin;details["native-end"]=native->end;}
    return rejectTrialIntegrity("CBF frame clock does not match the controlled scheduler interval",details);
}
}
