#include "Engine.hpp"
using namespace geode::prelude;
namespace fwc {
namespace {
double verticalUnitsPerTick(PlayerObject* player,float timeWarp){
    // PlayerObject::update uses 60 Hz units and multiplies free vertical
    // movement by 0.9. Wave and non-platformer dash derive Y from X speed.
    const double step=(60./TPS)*std::clamp(double(timeWarp),0.,1.);
    if(player->m_isSideways)return player->getCurrentXVelocity()*step;
    if(player->m_isDashing)return player->m_dashY*(player->m_isPlatformer?.9:player->getCurrentXVelocity())*step;
    if(player->m_isDart)return std::abs(player->getCurrentXVelocity())*step*(player->m_vehicleSize==1.f?1.:2.);
    return player->m_yVelocity*.9*step;
}
}
PlayerCenters Engine::playerCenters() const{
    PlayerCenters centers;
    centers.active={layer&&layer->m_player1,layer&&layer->m_player2&&layer->m_gameState.m_isDualMode};
    for(int i=0;i<2;++i)if(centers.active[i]){
        auto p=(i?layer->m_player2:layer->m_player1)->getPosition();centers.position[i]={p.x,p.y};
    }
    return centers;
}
bool Engine::recordingReference() const{
    return m_phase==Phase::Baseline||m_phase==Phase::CbfRebase||m_phase==Phase::AccurateBaseline||(m_phase==Phase::Refine&&m_iterations==-3);
}
void Engine::sampleReferencePath(){
    if(!running||m_phase==Phase::Advance)return;
    auto time=m_endpointTime.value_or(physicsTime());
    if(m_phase==Phase::BaselineVerify){
        if(m_cbfEnabled)return;
        auto* expected=m_referencePath.at(time);
        if(!expected||!centersWithin(playerCenters(),*expected,.0001))requestRecovery("Checkpoint +0 path differs from the unmodified control");
        return;
    }
    if(recordingReference())m_referencePath.add(time,playerCenters(),m_evidence.completion);
}
std::optional<bool> Engine::currentOutcome(double until){
    bool dead=!layer->m_player1||layer->m_player1->m_isDead||(layer->m_gameState.m_isDualMode&&layer->m_player2&&layer->m_player2->m_isDead);
    auto time=m_endpointTime.value_or(physicsTime());
    auto result=attemptOutcome(m_evidence,dead,time,until);
    if(result&&*result&&running&&m_phase!=Phase::Advance){
        bool needsPartner=pairActive()&&m_phase!=Phase::OptimizeFirst&&currentPair().second.has_value();
        if(!m_evidence.targetDispatched||(needsPartner&&!m_evidence.partnerDispatched)){
            if(m_evidence.completion)return false;
            rejectTrialIntegrity("The judgment time was reached before the measured input group was dispatched");
            return {};
        }
    }
    // Successful terminal state has no comparable later collision position.
    if(result&&*result&&m_evidence.completion)return result;
    if(!result||!*result||!running||m_phase==Phase::Advance||m_phase==Phase::OptimizeFirst||m_phase==Phase::OptimizeRebase||recordingReference())return result;
    auto const& reference=m_referencePath;
    auto expected=reference.endpoint(time);
    if(!expected){
        status=fmt::format("No normal macro path reference at f{}; unfinished trial discarded",time);
        log::error("FWC {}",status);m_action=Action::AuditFailed;return {};
    }
    auto actual=playerCenters();
    const auto warp=layer->m_gameState.m_timeWarp;
    std::array<double,2> vertical{verticalUnitsPerTick(layer->m_player1,warp),
        actual.active[1]?verticalUnitsPerTick(layer->m_player2,warp):0.};
    PathDistanceLimits limits{endpointDistanceLimit(vertical[0],profile.config.radius),
        endpointDistanceLimit(vertical[1],profile.config.radius)};
    if(!expected->within(actual,limits)){
        // A shifted input may legitimately take a different path. This is
        // its survival outcome, not evidence that its checkpoint is corrupt.
        // The ordinary trial driver restores the current anchor afterwards.
        m_evidence.pathDiverged=true;
        writeCbfTrace(matjson::makeObject({{"event","endpoint-path-rejected"},{"input-number",m_input+1},{"frame",time},{"offset",m_offset},{"variant",m_variant},
            {"limit",limits[0]},{"p2-limit",limits[1]},{"p1-vertical-units-per-tick",vertical[0]},{"p2-vertical-units-per-tick",vertical[1]},
            {"actual-x",actual.position[0].x},{"actual-y",actual.position[0].y},{"reference-x",expected->centers.position[0].x},{"reference-y",expected->centers.position[0].y},{"recovery","reject candidate; retry from current anchor"}}));
        log::info("FWC endpoint path rejection at f{}: limits P1 {:.3f}, P2 {:.3f}; vertical units/tick {:.3f}, {:.3f}; interpolated {}; P1 actual ({},{}) expected ({},{})",
            time,limits[0],limits[1],vertical[0],vertical[1],expected->interpolated,actual.position[0].x,actual.position[0].y,expected->centers.position[0].x,expected->centers.position[0].y);
        return false;
    }
    return true;
}
}
