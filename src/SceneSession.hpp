#pragma once
#include <cstdint>

namespace fwc {
struct GameplayAvailability {
    bool active=false,initialized=false,running=false,paused=false;
    // GD pauses PlayLayer by invoking onExit, so Cocos' running bit is false
    // while the level and its PauseLayer are still valid for FW operations.
    bool ready() const{return active&&initialized&&(running||paused);}
};
// A session belongs to one scene incarnation, rather than one pointer address.
// Cleanup always runs after revoking access to the previous scene. Late exit
// callbacks from another scene cannot close its replacement.
template<class Layer> class SceneSession {
    std::uint64_t m_generation=0;
protected:
    template<class Cleanup,class Ready>
    void bindScene(Layer* next,bool ownerAlive,Cleanup cleanup,Ready ready){
        if(!next||(next==layer&&ownerAlive))return;
        layer=nullptr;++m_generation;cleanup();
        layer=next;ready(next);
    }
    template<class Cleanup>
    void unbindScene(Layer* source,Cleanup cleanup){
        if(source!=layer)return;
        layer=nullptr;++m_generation;cleanup();
    }
    template<class Cleanup>
    void sceneExit(Layer* source,bool active,bool paused,Cleanup cleanup){
        if(active&&paused)return;
        unbindScene(source,cleanup);
    }
public:
    Layer* layer=nullptr;
    std::uint64_t sessionGeneration() const{return m_generation;}
};
}
