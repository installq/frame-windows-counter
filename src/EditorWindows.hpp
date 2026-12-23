#pragma once
#include "Storage.hpp"
#include "WindowOverlay.hpp"
#include <Geode/binding/LevelEditorLayer.hpp>
#include <map>

namespace fwc {
// Independent of Engine's PlayLayer lifetime; editor nodes never become
// GameObjects and are not serialized into the edited level.
class EditorWindows {
    bool m_refreshPending=false;
    std::map<std::string,WindowOverlay> m_latest;
    std::optional<WindowOverlay> latest(std::string const& key);
public:
    static EditorWindows& get();
    static std::string levelKey(GJGameLevel*);
    void remember(std::string const& key,Macro const&,Profile const&,bool onlyCurrent=false);
    void attach(LevelEditorLayer*);
    void refreshWhenReady();
    void refresh();
};
// Every caption is drawn after every symbol, including overlapping markers.
class WindowMarkerLayer : public cocos2d::CCNode {
    cocos2d::CCNode* m_labels=nullptr;
    bool init() override;
public:
    static WindowMarkerLayer* create();
    cocos2d::CCNode* addMarker(WindowMarker const&,bool comparison);
};
}
