#pragma once
#include "CbfTiming.hpp"
#include <Geode/Geode.hpp>
namespace fwc {
struct CbfRuntimeState {double begin=0,end=0,timestamp=0,capturedBegin=0;Frame capturedFrame=0;int steps=0;bool substep=false,captured=false,framePrimed=false,splittingEnabled=false;};
// Read-only bridge to the verified Windows CBF 1.5.0 binary. Never write its
// globals or STL containers. Unknown builds fail explicitly at Record start.
class CbfRecording {
    std::uint8_t* m_base=nullptr;
    CbfFrameClock m_clock;
public:
    geode::Result<> connect();
    bool connected() const{return m_base!=nullptr;}
    std::optional<CbfRuntimeState> runtime() const;
    void reset(){m_clock.clear();}
    void beginFrame(Frame first);
    geode::Result<CbfEventTime> accepted(int button,bool down,bool nativePlayer1,Frame nativeFrame) const;
};
}
