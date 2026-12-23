#include "Engine.hpp"
using namespace geode::prelude;
namespace fwc {
bool Engine::nextComparisonRelease(){
    int candidate=m_variant>=2?m_variant-1:0;
    for(;candidate<2*profile.config.radius;++candidate){
        int release=releaseSearchOffset(candidate);
        if(!releaseSearchLegal(macro,m_input,m_offset,release,m_bounds,m_cbfEnabled,verifiedPrefixCenters(m_cbfCenters,m_input)))continue;
        log::info("FWC comparison #{}: click {:+.5f}f, release {:+}f",m_input+1,m_offset,release);
        launch(m_offset,candidate+2);return true;
    }
    return false;
}
}
