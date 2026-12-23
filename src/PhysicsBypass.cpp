#include "PhysicsBypass.hpp"
#include <Geode/Geode.hpp>
#include <Geode/ui/Notification.hpp>
#include "../third_party/eclipse/config.hpp"

using namespace geode::prelude;
namespace fwc {
std::string PhysicsBypass::begin(){
    if(!switches.empty())return "Previous physics settings have not been restored";
    constexpr auto eclipseID="eclipse.eclipse-menu";
    constexpr auto eclipseKey="global.tpsbypass.toggle";
    auto* loader=Loader::get();
    if(auto* mod=loader->getLoadedMod(eclipseID)){
        // Eclipse's public API applies both its patch and the associated
        // hooks. Writing config.json directly would leave live physics intact.
        auto const& api=eclipse::__internal__::getVTable();
        if(api.Config_getBoolInternal&&api.Config_setBoolInternal){
            add({eclipseID, [=]{return eclipse::config::getInternal<bool>(eclipseKey,false);},
                [=](bool value){
                    eclipse::config::setInternal<bool>(eclipseKey,value);
                    log::info("FWC Eclipse Physics Bypass {} (readback {})",value?"restored":"disabled",
                        eclipse::config::getInternal<bool>(eclipseKey,!value));
                }});
        }else{
            for(auto* hook:mod->getHooks())
                if(hook->getDisplayName().ends_with("GJBaseGameLayer::getModifiedDelta")&&hook->isEnabled())
                    return "Disable Eclipse Physics Bypass manually. Eclipse config API is unavailable.";
            log::warn("FWC cannot access the Eclipse config API. No active TPS hook detected.");
        }
    }
    for(auto* mod:loader->getAllMods()){
        if(!mod->isLoaded()||mod==Mod::get()||mod->getID()==eclipseID||
           mod->getID()=="syzzi.click_between_frames")continue; // handled by guardCbfMode
        auto before=switches.size();
        for(auto const& key:mod->getSettingKeys()){
            auto toggle=geode::cast::typeinfo_pointer_cast<BoolSettingV3>(mod->getSetting(key));
            if(!toggle||(!physicsBypassKey(key)&&!physicsBypassKey(toggle->getName().value_or(""))))continue;
            auto label=fmt::format("{}/{}",mod->getID(),key);
            add({label,[toggle]{return toggle->getValue();},[toggle,label](bool enabled){
                toggle->setValue(enabled);
                log::info("FWC physics bypass {} set to {}",label,enabled);
            }});
        }
        auto id=compactSettingName(mod->getID());
        if(before==switches.size()&&id.find("megahack")!=std::string::npos&&id.find("installer")==std::string::npos){
            log::warn("FWC cannot control {} Physics Bypass. Disable it manually.",mod->getID());
            Notification::create("FWC: Check Mega Hack Physics Bypass is OFF",NotificationIcon::Warning,4.f)->show();
        }
    }
    for(auto& item:switches)log::info("FWC physics bypass {} before task: {}",item.name,item.original);
    if(auto failed=enforce();!failed.empty()){
        restore();
        return "Could not disable Physics Bypass in "+failed;
    }
    return {};
}
}
