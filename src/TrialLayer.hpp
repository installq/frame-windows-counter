#pragma once
#include "GameStateFields.hpp"
#include "Core.hpp"
namespace fwc {
template<class State> struct TrialGameState {
#define FWC_STATE_MEMBER(name) decltype(State::name) name{};
    FWC_GAME_STATE_FIELDS(FWC_STATE_MEMBER)
#undef FWC_STATE_MEMBER
    void capture(State const& state){
#define FWC_STATE_CAPTURE(name) name=state.name;
        FWC_GAME_STATE_FIELDS(FWC_STATE_CAPTURE)
#undef FWC_STATE_CAPTURE
    }
    void restore(State& state) const{
#define FWC_STATE_RESTORE(name) state.name=name;
        FWC_GAME_STATE_FIELDS(FWC_STATE_RESTORE)
#undef FWC_STATE_RESTORE
    }
};
// Value-only level state. Leave native object working sets and scene ownership
// to loadFromCheckpoint; overwriting their raw pointer tables can corrupt GD.
template<class Layer> struct TrialLayer {
    TrialGameState<decltype(Layer::m_gameState)> state;
    decltype(Layer::m_varianceValues) variance;
    TriggerCursor draws;
    decltype(Layer::m_recordSeed) recordSeed{};
    decltype(Layer::m_randomSeed) randomSeed{};
    decltype(Layer::m_replayRandSeed) replaySeed{};
    decltype(Layer::m_currentStep) step{};
    void capture(Layer const* layer){
        state.capture(layer->m_gameState);variance=layer->m_varianceValues;
        recordSeed=layer->m_recordSeed;randomSeed=layer->m_randomSeed;replaySeed=layer->m_replayRandSeed;step=layer->m_currentStep;
    }
    void restore(Layer* layer) const{
        state.restore(layer->m_gameState);layer->m_varianceValues=variance;
        layer->m_recordSeed=recordSeed;layer->m_randomSeed=randomSeed;layer->m_replayRandSeed=replaySeed;layer->m_currentStep=step;
    }
};
}
