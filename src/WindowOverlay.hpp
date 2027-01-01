#pragma once
#include "ProfileJSON.hpp"

namespace fwc {
// Presentation only. Never used as measurement/cache input.
struct WindowMarker {
    std::size_t index=0;
    bool down=false;
    float x=0,y=0;
    std::string label,comparisonLabel;
    std::optional<double> width;
    std::string oneDecimalLabel,oneDecimalComparisonLabel;
    bool wide=false;
    bool operator==(WindowMarker const&) const = default;
};
struct WindowOverlay {
    std::string levelKey,revision,source;
    std::vector<WindowMarker> markers;
    bool modeAware=true;
    bool operator==(WindowOverlay const&) const = default;
};
bool displayableWindow(Measurement const&,int radius,bool showWide);
std::vector<WindowMarker> windowMarkers(Profile const&,Macro const&,bool showWide=false);
std::string const& markerDisplay(WindowMarker const&,bool comparison,int decimals);
bool upgradeOverlayLabels(WindowOverlay&,matjson::Value const& profile);
matjson::Value encodeWindowOverlay(WindowOverlay const&);
WindowOverlay decodeWindowOverlay(matjson::Value const&,std::string const& expectedKey);
}
