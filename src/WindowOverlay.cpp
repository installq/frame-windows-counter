#include "WindowOverlay.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <map>
#include <stdexcept>

namespace fwc {
bool displayableWindow(Measurement const& result,int radius,bool showWide){
    if(visibleMeasurement(result,radius))return true;
    if(!showWide||!result.complete)return false;
    if(result.ignored||feedbackWidth(result).value_or(0)>radius)return true;
    if(result.accurateWidth)return *result.accurateWidth>radius;
    return std::any_of(result.windows.begin(),result.windows.end(),[&](Window const& w){return w.original&&w.width>radius;});
}
std::vector<WindowMarker> windowMarkers(Profile const& profile,Macro const& macro,bool showWide){
    std::vector<WindowMarker> rows;
    for(auto const& result:profile.results){
        if(!displayableWindow(result,profile.config.radius,showWide)||result.index>=macro.inputs.size())continue;
        auto const& input=macro.inputs[result.index];
        auto label=[&](bool comparison,int decimals){
            if(result.ignored&&result.display.empty()&&result.customLabel.empty())return ">"+std::to_string(profile.config.radius);
            return markerLabel(result,!profile.config.wholeFrames(),comparison,decimals);
        };
        rows.push_back({result.index,input.down,result.hasPosition?result.x:input.x,result.hasPosition?result.y:input.y,
            label(false,2),label(true,2),feedbackWidth(result),label(false,1),label(true,1),!visibleMeasurement(result,profile.config.radius)});
    }
    return rows;
}
std::string const& markerDisplay(WindowMarker const& marker,bool comparison,int decimals){
    auto const& shortLabel=comparison?marker.oneDecimalComparisonLabel:marker.oneDecimalLabel;
    return decimals==1&&!shortLabel.empty()?shortLabel:comparison?marker.comparisonLabel:marker.label;
}
bool upgradeOverlayLabels(WindowOverlay& overlay,matjson::Value const& profile){
    try{
        auto field=[&]<class T>(matjson::Value const& value,char const* key){auto item=value[key].as<T>();if(!item)throw std::runtime_error("Invalid overlay source");return item.unwrap();};
        auto hash=field.operator()<std::string>(profile,"macro-sha256");
        if(field.operator()<std::string>(profile,"format")!="installb.fww"||hash.empty()||!overlay.source.starts_with(hash+"-")||field.operator()<std::string>(profile,"measured-level-sha256")!=overlay.revision)return false;
        std::map<std::size_t,Measurement> values;
        auto readWindows=[&](matjson::Value const& json){std::vector<Window> windows;
            for(auto const& item:field.operator()<std::vector<matjson::Value>>(json,"windows")){
                Window window;window.width=field.operator()<double>(item,"width");window.openLeft=field.operator()<bool>(item,"open-left");window.openRight=field.operator()<bool>(item,"open-right");
                if(!std::isfinite(window.width)||window.width<0)throw std::runtime_error("Invalid overlay width");windows.push_back(window);
            }return windows;
        };
        for(auto const& item:field.operator()<std::vector<matjson::Value>>(profile,"measurements")){
            Measurement value;value.index=field.operator()<std::size_t>(item,"index");value.complete=true;
            value.ignored=field.operator()<bool>(item,"ignored");value.display=field.operator()<std::string>(item,"display-override");value.windows=readWindows(item);
            if(item.contains("text-override"))value.customLabel=field.operator()<std::string>(item,"text-override");
            if(item.contains("accurate-width"))value.accurateWidth=field.operator()<int>(item,"accurate-width");
            if(item.contains("release-comparison")){auto const& comparison=item["release-comparison"];value.releaseComparison=ReleaseComparison{field.operator()<bool>(comparison,"ignored"),{},readWindows(comparison)};}
            values.emplace(value.index,std::move(value));
        }
        auto updated=overlay;
        bool decimals=field.operator()<std::string>(profile,"mode")!="fast";
        for(auto& marker:updated.markers)if(marker.oneDecimalLabel.empty()||!overlay.modeAware){
            auto found=values.find(marker.index);if(found==values.end())return false;auto const& value=found->second;
            marker.label=markerLabel(value,decimals,false,2);marker.comparisonLabel=markerLabel(value,decimals,true,2);
            marker.oneDecimalLabel=markerLabel(value,decimals,false,1);marker.oneDecimalComparisonLabel=markerLabel(value,decimals,true,1);
        }
        updated.modeAware=true;
        bool changed=updated!=overlay;overlay=std::move(updated);return changed;
    }catch(std::exception const&){return false;}
}
matjson::Value encodeWindowOverlay(WindowOverlay const& overlay){
    auto rows=matjson::Value::array();
    for(auto const& row:overlay.markers){
        auto value=matjson::makeObject({{"index",row.index},{"down",row.down},{"x",row.x},{"y",row.y},{"label",row.label},{"comparison-label",row.comparisonLabel}});
        if(!row.oneDecimalLabel.empty())value["one-decimal-label"]=row.oneDecimalLabel;
        if(!row.oneDecimalComparisonLabel.empty())value["one-decimal-comparison-label"]=row.oneDecimalComparisonLabel;
        if(row.wide)value["wide"]=true;
        value["width"]=row.width?matjson::Value(*row.width):matjson::Value(nullptr);rows.push(value);
    }
    return matjson::makeObject({{"format","installb.fw-overlay"},{"version",1},{"level-key",overlay.levelKey},{"level-revision",overlay.revision},{"source",overlay.source},{"mode-aware",overlay.modeAware},{"markers",rows}});
}
WindowOverlay decodeWindowOverlay(matjson::Value const& json,std::string const& expectedKey){
    auto field=[&]<class T>(matjson::Value const& value,char const* key){auto result=value[key].as<T>();if(!result)throw std::runtime_error(std::string("Invalid editor overlay field: ")+key);return result.unwrap();};
    if(field.operator()<std::string>(json,"format")!="installb.fw-overlay"||field.operator()<int>(json,"version")!=1)throw std::runtime_error("Unsupported editor overlay");
    WindowOverlay overlay;overlay.modeAware=json.contains("mode-aware")&&field.operator()<bool>(json,"mode-aware");overlay.levelKey=field.operator()<std::string>(json,"level-key");overlay.revision=field.operator()<std::string>(json,"level-revision");overlay.source=field.operator()<std::string>(json,"source");
    if(overlay.levelKey.empty()||overlay.levelKey!=expectedKey||overlay.source.empty())throw std::runtime_error("Editor overlay belongs to another level or has no source");
    auto rows=field.operator()<std::vector<matjson::Value>>(json,"markers");if(rows.size()>2'000'000)throw std::runtime_error("Too many editor markers");
    std::set<std::size_t> seen;
    for(auto const& row:rows){
        WindowMarker marker{field.operator()<std::size_t>(row,"index"),field.operator()<bool>(row,"down"),field.operator()<float>(row,"x"),field.operator()<float>(row,"y"),field.operator()<std::string>(row,"label"),field.operator()<std::string>(row,"comparison-label")};
        if(!row["width"].isNull())marker.width=field.operator()<double>(row,"width");
        if(row.contains("one-decimal-label"))marker.oneDecimalLabel=field.operator()<std::string>(row,"one-decimal-label");
        if(row.contains("one-decimal-comparison-label"))marker.oneDecimalComparisonLabel=field.operator()<std::string>(row,"one-decimal-comparison-label");
        if(row.contains("wide"))marker.wide=field.operator()<bool>(row,"wide");
        if(!seen.insert(marker.index).second||!std::isfinite(marker.x)||!std::isfinite(marker.y)||(marker.width&&(!std::isfinite(*marker.width)||*marker.width<0)))throw std::runtime_error("Invalid editor marker");
        overlay.markers.push_back(std::move(marker));
    }
    return overlay;
}
}
