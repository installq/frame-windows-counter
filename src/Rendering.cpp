#include "Engine.hpp"
#include "Rendering.hpp"
#include <Geode/modify/CCDirector.hpp>
#include <Geode/modify/CCNode.hpp>
#include <atomic>
using namespace geode::prelude;

namespace {
std::atomic_bool suppressDrawing=false;
}

void fwc::syncRunRendering(){
    // Only scene traversal is suppressed. Leave OpenGL entry points, clears,
    // buffer presentation and driver/context synchronization entirely native.
    // No enable/disable/patch operations occur during scene transitions.
    suppressDrawing.store(Engine::get().skipRendering(),std::memory_order_relaxed);
}
void fwc::resetRunRendering(){suppressDrawing.store(false,std::memory_order_relaxed);}
bool fwc::runDrawingSuppressed(){return suppressDrawing.load(std::memory_order_relaxed);}

$on_mod(Loaded){log::info("FWC Run rendering: scene traversal only; native OpenGL and buffer presentation are not hooked");}

class $modify(FWCRunNodeRendering,CCNode){
    void visit(){
        // Atomic-only read: no Engine, WeakRef or UI work in drawing callbacks.
        // Normal loading/editor/Replay frames follow the original visit chain.
        if(fwc::runDrawingSuppressed())return;
        CCNode::visit();
    }
};
class $modify(FWCRunStatisticsRendering,CCDirector){
    void showStats(){
        if(fwc::runDrawingSuppressed())return;
        CCDirector::showStats();
    }
};
