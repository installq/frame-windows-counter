#pragma once
#include "Engine.hpp"
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/async.hpp>

namespace fwc {
class Panel : public geode::Popup {
    enum class Tab {Macros,Windows,Profiles};
    Tab m_tab=Tab::Macros;
    geode::WeakRef<PauseLayer> m_pause;
    std::uint64_t m_session=0;
    geode::ScrollLayer* m_scroll=nullptr;
    cocos2d::CCLabelBMFont* m_summary=nullptr;
    cocos2d::CCLabelBMFont* m_config=nullptr;
    CCMenuItemSpriteExtra* m_pageButton=nullptr;
    CCMenuItemSpriteExtra* m_radiusButton=nullptr;
    CCMenuItemSpriteExtra* m_previousPage=nullptr;
    CCMenuItemSpriteExtra* m_nextPage=nullptr;
    cocos2d::CCNode* m_saveAction=nullptr;
    geode::TextInput* m_search=nullptr;
    cocos2d::CCNode* m_importAction=nullptr;
    cocos2d::CCNode* m_showWideAction=nullptr;
    cocos2d::CCNode* m_hideWideAction=nullptr;
    cocos2d::CCNode* m_unloadAction=nullptr;
    cocos2d::CCLabelBMFont* m_modeHint=nullptr;
    std::array<CCMenuItemSpriteExtra*,5> m_modeButtons{};
    std::size_t m_page=0,m_pages=1,m_highlight=std::size_t(-1);
    std::string m_query;
    struct MacroRow {std::string name,label;};
    std::map<fs::path,MacroRow> m_macroRows;
    std::map<std::size_t,std::string> m_drafts;
    std::map<std::size_t,std::string> m_textDrafts;
    void clearDrafts(){m_drafts.clear();m_textDrafts.clear();}
    std::vector<std::size_t> m_rows;
    std::vector<fs::path> m_files;
    geode::async::TaskHolder<geode::utils::file::PickResult> m_picker;
    bool init(PauseLayer*);
    MacroRow const& macroRow(fs::path const&);
    void refreshMacroFiles();
    std::optional<fs::path> pickedMacro(cocos2d::CCObject*) const;
    void refresh(bool center=false,bool preserveScroll=false);
    void rememberNext();
    void resume();
    void onMacros(cocos2d::CCObject*);
    void onWindows(cocos2d::CCObject*);
    void onProfiles(cocos2d::CCObject*);
    void onPick(cocos2d::CCObject*);
    void onDelete(cocos2d::CCObject*);
    void onDuplicate(cocos2d::CCObject*);
    void onRename(cocos2d::CCObject*);
    void onExport(cocos2d::CCObject*);
    void onImport(cocos2d::CCObject*);
    void onToggleWide(cocos2d::CCObject*);
    void onUnload(cocos2d::CCObject*);
    void onNew(cocos2d::CCObject*);
    void onResumeRecording(cocos2d::CCObject*);
    void onRun(cocos2d::CCObject*);
    void onDebugStart(cocos2d::CCObject*);
    void onReplay(cocos2d::CCObject*);
    void onStop(cocos2d::CCObject*);
    void onSave(cocos2d::CCObject*);
    void onMode(cocos2d::CCObject*);
    void onLess(cocos2d::CCObject*);
    void onMore(cocos2d::CCObject*);
    void onEditRadius(cocos2d::CCObject*);
    void onEditPage(cocos2d::CCObject*);
    void onPrev(cocos2d::CCObject*);
    void onNext(cocos2d::CCObject*);
    void onFolder(cocos2d::CCObject*);
public:
    static Panel* create(PauseLayer*);
};
}
