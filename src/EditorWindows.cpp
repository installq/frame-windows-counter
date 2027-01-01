#include "GeodeFiles.hpp"
#include "EditorWindows.hpp"
#include "Engine.hpp"
#include "OutlinedLabel.hpp"
#include <Geode/utils/hash.hpp>
#include <Geode/utils/file.hpp>
#include <cmath>
#include <algorithm>

using namespace geode::prelude;
namespace fwc {
EditorWindows& EditorWindows::get(){static EditorWindows overlay;return overlay;}
std::string EditorWindows::levelKey(GJGameLevel* level){
    if(!level)return {};
    // Local editor indices identify the level while its geometry changes.
    // Downloaded/official IDs live in a separate namespace from local copies.
    if(level->m_levelType==GJLevelType::Editor)return fmt::format("editor:{}",level->m_levelIndex);
    int id=level->m_levelID;
    if(id>0)return fmt::format("level:{}:{}",int(level->m_levelType),id);
    return "revision:"+fwc::digest256(std::string(level->m_levelString)).toString();
}
std::optional<WindowOverlay> EditorWindows::latest(std::string const& key){
    if(auto found=m_latest.find(key);found!=m_latest.end())return found->second;
    auto saved=readWindowOverlay(key);
    if(!saved){log::warn("FWC editor overlay: {}",saved.unwrapErr());return {};}
    if(saved.unwrap()){
        auto overlay=*saved.unwrap();
        if((!overlay.modeAware||std::any_of(overlay.markers.begin(),overlay.markers.end(),[](auto const& marker){return marker.oneDecimalLabel.empty();}))&&fs::path(overlay.source).filename()==fs::path(overlay.source)){
            auto profile=file::readJson(asp::fs::Path::fromStdPath(profileDirectory()/overlay.source));if(profile)upgradeOverlayLabels(overlay,profile.unwrap());
        }
        m_latest.emplace(key,overlay);return overlay;
    }
    return {};
}
void EditorWindows::remember(std::string const& key,Macro const& macro,Profile const& profile,bool onlyCurrent){
    if(key.empty()||profile.hash.empty())return;
    WindowOverlay next{key,profile.level,profileFileName(profile.hash,profile.config,profile.level,profile.accurateVersion,profile.solverVersion,profile.pathDistance.value_or(DefaultPathDistance)),windowMarkers(profile,macro,true)};
    auto previous=latest(key);
    if(onlyCurrent&&(!previous||previous->source!=next.source||previous->revision!=next.revision))return;
    if(previous&&*previous==next)return;
    // Empty results intentionally replace the previous view when a new Run
    // starts; unfinished work cannot leave an unrelated older overlay behind.
    m_latest.insert_or_assign(key,next);
    auto saved=writeWindowOverlay(next);if(!saved)log::warn("FWC editor overlay save: {}",saved.unwrapErr());
    if(auto* editor=LevelEditorLayer::get();editor&&levelKey(editor->m_level)==key)refresh();
}
void EditorWindows::attach(LevelEditorLayer* editor){
    // Save and Play waits for the old layer's destructor to start loadLevel.
    // Even Geode 5 WeakRef retains the editor until the next lock/destruction.
    m_refreshPending=editor&&editor->m_editorUI;
}
void EditorWindows::refreshWhenReady(){
    if(m_refreshPending)refresh();
}
namespace {
class MarkerCaption : public CCNode {
    OutlinedLabel* m_label=nullptr;
    float m_offset=0;
public:
    static MarkerCaption* create(std::string const& text,ccColor3B color,float offset){
        auto* node=new MarkerCaption;
        if(!node->init()){delete node;return nullptr;}
        bool left=Mod::get()->getSettingValue<bool>("marker-left");
        node->m_offset=left?-offset:offset;
        node->m_label=OutlinedLabel::create(text);
        node->m_label->setColor(color);
        node->m_label->setScale(.32f*float(Mod::get()->getSettingValue<double>("marker-label-size")));
        node->m_label->setAnchorPoint({left?1.f:0.f,.5f});node->m_label->setPosition({node->m_offset,offset});
        node->addChild(node->m_label);node->autorelease();return node;
    }
    void visit() override{
        if(!isVisible())return;
        // Native mode ceilings can cover text well below the screen edge.
        // Place toward the screen middle using the marker's current center,
        // after camera transforms, rather than testing the label's top edge.
        bool below=convertToWorldSpace({0,0}).y>=CCDirector::sharedDirector()->getWinSize().height*.5f;
        m_label->setPosition({m_offset,below?-std::abs(m_offset):std::abs(m_offset)});
        CCNode::visit();
    }
};
class MarkerSymbol : public CCNode {
    Ref<MarkerCaption> m_caption;
public:
    static MarkerSymbol* create(MarkerCaption* caption){
        auto* node=new MarkerSymbol;
        if(!node->init()){delete node;return nullptr;}
        node->m_caption=caption;node->autorelease();return node;
    }
    void setVisible(bool visible) override{
        CCNode::setVisible(visible);if(m_caption)m_caption->setVisible(visible);
    }
};
}
WindowMarkerLayer* WindowMarkerLayer::create(){
    auto* node=new WindowMarkerLayer;
    if(!node->init()){delete node;return nullptr;}
    node->autorelease();return node;
}
bool WindowMarkerLayer::init(){
    if(!CCNode::init())return false;
    m_labels=CCNode::create();m_labels->setID("fw-marker-labels"_spr);addChild(m_labels,1);return true;
}
CCNode* WindowMarkerLayer::addMarker(WindowMarker const& marker,bool comparison){
    ccColor3B color{140,160,180};if(marker.width){auto rgb=windowStyle(*marker.width).color;color={rgb[0],rgb[1],rgb[2]};}
    float symbolSize=float(Mod::get()->getSettingValue<double>("marker-symbol-size"));
    float radius=9.f*symbolSize,strokeScale=std::min(1.f,symbolSize);
    auto const& text=markerDisplay(marker,comparison,int(Mod::get()->getSettingValue<int64_t>("marker-decimals")));
    auto* caption=MarkerCaption::create(text,color,radius+4.5f);caption->setPosition({marker.x,marker.y});m_labels->addChild(caption);
    auto* row=MarkerSymbol::create(caption);row->setPosition({marker.x,marker.y});addChild(row,0);
    auto* draw=CCDrawNode::create();std::vector<CCPoint> points;int sides=marker.down?32:4;
    for(int i=0;i<sides;++i){float a=float(i)*6.2831853f/sides;points.push_back({std::cos(a)*radius,std::sin(a)*radius});}
    draw->drawPolygon(points.data(),points.size(),{0,0,0,0},3.5f*strokeScale,{0,0,0,1});
    draw->drawPolygon(points.data(),points.size(),{0,0,0,0},1.5f*strokeScale,{color.r/255.f,color.g/255.f,color.b/255.f,1});row->addChild(draw);
    return row;
}
void EditorWindows::refresh(){
    auto* editor=LevelEditorLayer::get();
    if(!editor||!editor->m_editorUI||!editor->m_level){m_refreshPending=false;return;}
    // Editor init can run before Cocos has installed the new scene. Avoid
    // profile I/O and marker construction in either direction of that handoff.
    auto* scene=CCDirector::sharedDirector()->getRunningScene();
    CCNode* root=editor;
    while(root&&root!=scene)root=root->getParent();
    if(!root||!editor->isRunning()||!editor->m_objectLayer){m_refreshPending=true;return;}
    m_refreshPending=false;
    auto* world=editor->m_objectLayer;
    if(auto* old=world->getChildByID("fw-editor-markers"_spr))old->removeFromParentAndCleanup(true);
    auto saved=latest(levelKey(editor->m_level));if(!saved)return;
    auto* markers=WindowMarkerLayer::create();markers->setID("fw-editor-markers"_spr);world->addChild(markers,10000);
    bool showWide=showWideWindows();
    for(auto const& marker:saved->markers)if(!marker.wide||showWide)markers->addMarker(marker,false);
}
}
