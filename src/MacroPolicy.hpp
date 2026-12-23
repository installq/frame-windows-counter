#pragma once
#include "Core.hpp"
namespace fwc {
// Preserve the v4 recorder/codec, but keep CBF source macros inactive until
// their recording/playback route is explicitly re-enabled here.
inline constexpr bool CbfMacroSourcesEnabled=false;
inline bool recordingUsesCbf(Config const& selected){return CbfMacroSourcesEnabled&&selected.cbf;}
inline bool macroSourceActive(Macro const& source){return CbfMacroSourcesEnabled||!source.cbf;}
inline bool executionUsesCbf(bool replayOnly,Config const& selected,Macro const& source){
    return replayOnly?CbfMacroSourcesEnabled&&source.cbf:selected.cbf;
}
}
