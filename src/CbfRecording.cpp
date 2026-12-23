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
    auto path=mod->getBinaryPath();std::ifstream input(path,std::ios::binary);
    if(!input)return Err("Cannot verify the installed CBF recording interface");
    std::string bytes{std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()};
    if(geode::sha256(bytes).toString()!="2499a09abde9afcda2072df6bdfc5ea1536104690493e0d92dfc71700a07f914")
        return Err("CBF recording needs the supported Windows CBF v1.5.0 build; this binary has no verified timestamp interface");
    auto* base=reinterpret_cast<std::uint8_t*>(GetModuleHandleW(path.c_str()));
    if(!base)return Err("Cannot locate the loaded CBF module");
    // Instructions referencing currentFrameTime and the nextInput being
    // delivered. Check loaded code as well as the file fingerprint.
    constexpr std::uint8_t clock[]{0xf2,0x0f,0x11,0x05,0x83,0x44,0x03,0x00}; // daed -> 41f78
    constexpr std::uint8_t event[]{0x44,0x0f,0xb6,0x0d,0xfc,0x8f,0x02,0x00}; // 11099 -> 3a09d
    // Optimized inverse firstFrame/skipUpdate stores in the first-frame branch.
    // The read-only state tells us when focus loss rearmed CBF after Run began.
    constexpr std::uint8_t prime[]{0xc6,0x05,0x26,0x2c,0x03,0x00,0x00,0xc6,0x05,0x1e,0x2c,0x03,0x00,0x01}; // f354 -> 41f81=0, 41f80=1
    if(std::memcmp(base+0xdaed,clock,sizeof(clock))||std::memcmp(base+0x11099,event,sizeof(event))||std::memcmp(base+0xf354,prime,sizeof(prime)))return Err("Loaded CBF timestamp signature differs from the supported build");
    static_assert(offsetof(PlayerButtonCommand,m_timestamp)==16);
    static_assert(offsetof(PlayerButtonCommand,m_isPush)==4&&offsetof(PlayerButtonCommand,m_isPlayer2)==5&&sizeof(PlayerButtonCommand)==24);
    m_base=base;return Ok();
}
void CbfRecording::beginFrame(Frame first){
    reset();if(!m_base)return;double begin=0;
    std::memcpy(&begin,m_base+0x41f70,sizeof(double));m_clock.capture(first,begin);
}
std::optional<CbfRuntimeState> CbfRecording::runtime() const{
    if(!m_base)return {};
    CbfRuntimeState state;
    state.captured=m_clock.captured;state.capturedBegin=m_clock.begin;state.capturedFrame=m_clock.first;
    std::memcpy(&state.begin,m_base+0x41f70,sizeof(double));
    std::memcpy(&state.end,m_base+0x41f78,sizeof(double));
    std::memcpy(&state.steps,m_base+0x41f98,sizeof(int));
    state.substep=m_base[0x41fbb]!=0;
    state.framePrimed=m_base[0x41f80]!=0;state.splittingEnabled=m_base[0x41f81]!=0;
    PlayerButtonCommand command;std::memcpy(&command,m_base+0x3a098,sizeof(command));state.timestamp=command.m_timestamp;
    return state;
}
Result<CbfEventTime> CbfRecording::accepted(int button,bool down,bool nativePlayer1,Frame nativeFrame) const{
    if(!m_base)return Err("CBF recording interface is not connected");
    // CBF's first/resume frame can deliberately use GD's native command path.
    // That accepted input is a real native boundary, not a fractional event.
    if(!m_base[0x41fbb])return Ok(CbfEventTime{nativeFrame,0,true});
    int steps=0;std::memcpy(&steps,m_base+0x41f98,sizeof(int));
    double end=0;std::memcpy(&end,m_base+0x41f78,sizeof(double));
    PlayerButtonCommand command;std::memcpy(&command,m_base+0x3a098,sizeof(command));
    if(int(command.m_button)!=button||command.m_isPush!=down||!command.m_isPlayer2!=nativePlayer1)return Err("CBF accepted event does not match its original timestamp");
    try{return Ok(m_clock.accepted(end,steps,command.m_timestamp));}
    catch(std::exception const& error){return Err("{} (begin {}, end {}, steps {}, timestamp {})",error.what(),m_clock.begin,end,steps,command.m_timestamp);}
}
}
