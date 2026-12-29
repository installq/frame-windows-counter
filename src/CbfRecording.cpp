#include "GeodeFiles.hpp"
#include "CbfRecording.hpp"
#include <Geode/utils/hash.hpp>
#include <fstream>
#include <iterator>
#include <cstring>
using namespace geode::prelude;
namespace fwc {
Result<> CbfRecording::connect(){
    m_base=nullptr;reset();auto* mod=Loader::get()->getLoadedMod("syzzi.click_between_frames");
    if(!mod)return Err("CBF recording requires Click Between Frames");
    auto path=mod->getBinaryPath().toStdPath().unwrap();std::ifstream input(path,std::ios::binary);
    if(!input)return Err("Cannot verify the installed CBF recording interface");
    std::string bytes{std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()};
    if(fwc::digest256(bytes).toString()!="f58463cf76df47129e7a654083b109e4409365febd2c28906f55cf2ff54ff7c6")
        return Err("CBF recording needs the supported Windows CBF v1.5.2 build; this binary has no verified timestamp interface");
    auto* base=reinterpret_cast<std::uint8_t*>(GetModuleHandleW(path.c_str()));
    if(!base)return Err("Cannot locate the loaded CBF module");
    // Instructions referencing currentFrameTime and the nextInput being
    // delivered. Check loaded code as well as the file fingerprint.
    constexpr std::uint8_t clock[]{0xf2,0x0f,0x11,0x05,0x4b,0xe8,0x02,0x00};
    constexpr std::uint8_t event[]{0x44,0x0f,0xb6,0x35,0xd6,0x45,0x02,0x00};
    constexpr std::uint8_t prime[]{0xc6,0x05,0x80,0xd6,0x02,0x00,0x00,0xc6,0x05,0x78,0xd6,0x02,0x00,0x00};
    if(std::memcmp(base+0xc79d,clock,sizeof(clock))||std::memcmp(base+0xfabf,event,sizeof(event))||std::memcmp(base+0xd972,prime,sizeof(prime)))return Err("Loaded CBF timestamp signature differs from the supported build");
    static_assert(offsetof(PlayerButtonCommand,m_timestamp)==16);
    static_assert(offsetof(PlayerButtonCommand,m_isPush)==4&&offsetof(PlayerButtonCommand,m_isPlayer2)==5&&sizeof(PlayerButtonCommand)==24);
    m_base=base;return Ok();
}
void CbfRecording::beginFrame(Frame first){
    reset();if(!m_base)return;double begin=0;
    std::memcpy(&begin,m_base+0x3afe8,sizeof(double));m_clock.capture(first,begin);
}
std::optional<CbfRuntimeState> CbfRecording::runtime() const{
    if(!m_base)return {};
    CbfRuntimeState state;
    state.captured=m_clock.captured;state.capturedBegin=m_clock.begin;state.capturedFrame=m_clock.first;
    std::memcpy(&state.begin,m_base+0x3afe8,sizeof(double));
    std::memcpy(&state.end,m_base+0x3aff0,sizeof(double));
    std::memcpy(&state.steps,m_base+0x3b010,sizeof(int));
    state.substep=m_base[0x3b033]!=0;
    state.framePrimed=m_base[0x3aff8]!=0;state.splittingEnabled=m_base[0x3aff9]!=0;
    PlayerButtonCommand command;std::memcpy(&command,m_base+0x34098,sizeof(command));state.timestamp=command.m_timestamp;
    return state;
}
Result<CbfEventTime> CbfRecording::accepted(int button,bool down,bool nativePlayer1,Frame nativeFrame) const{
    if(!m_base)return Err("CBF recording interface is not connected");
    // CBF's first/resume frame can deliberately use GD's native command path.
    // That accepted input is a real native boundary, not a fractional event.
    if(!m_base[0x3b033])return Ok(CbfEventTime{nativeFrame,0,true});
    int steps=0;std::memcpy(&steps,m_base+0x3b010,sizeof(int));
    double end=0;std::memcpy(&end,m_base+0x3aff0,sizeof(double));
    PlayerButtonCommand command;std::memcpy(&command,m_base+0x34098,sizeof(command));
    if(int(command.m_button)!=button||command.m_isPush!=down||!command.m_isPlayer2!=nativePlayer1)return Err("CBF accepted event does not match its original timestamp");
    try{return Ok(m_clock.accepted(end,steps,command.m_timestamp));}
    catch(std::exception const& error){return Err("{} (begin {}, end {}, steps {}, timestamp {})",error.what(),m_clock.begin,end,steps,command.m_timestamp);}
}
}
