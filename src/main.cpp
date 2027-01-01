#include "Engine.hpp"
#include "Panel.hpp"
#include "EditorWindows.hpp"
#include "Rendering.hpp"
#include "CbfGameplayContext.hpp"
#include <Geode/modify/EditorPauseLayer.hpp>
#include <Geode/modify/GJGameLoadingLayer.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/RandTriggerGameObject.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/UILayer.hpp>
#include <Geode/utils/NodeIDs.hpp>
#include <Geode/utils/addresser.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
using namespace geode::prelude;
using fwc::Engine;
namespace {double accumulator=0;bool inGameTick=false;}
namespace {
// Geode 5.11 returns early when the committed value is already the default,
// even when the settings row has an edited, uncommitted value.
class SettingResetAccess : public SettingNodeV3 {
public:
    static void reset(SettingNodeV3* node){
        auto setting=node->getSetting();
        if(setting&&setting->getModID()==Mod::get()->getID()&&setting->isDefaultValue()&&node->hasUncommittedChanges()){
            auto resetDraft=&SettingResetAccess::onResetToDefault;
            (node->*resetDraft)();
            node->updateState(nullptr);
            SettingNodeValueChangeEventV3(Mod::get(),setting->getKey()).send(node,false);
            return;
        }
        node->resetToDefault();
    }
};
}
$on_mod(Loaded){
    auto reset=Mod::get()->hook(reinterpret_cast<void*>(geode::addresser::getNonVirtual(&SettingNodeV3::resetToDefault)),
        &SettingResetAccess::reset,"FWC settings draft reset");
    if(!reset)log::warn("Could not register settings reset fix: {}",reset.unwrapErr());
    listenForSettingChanges<bool>("skip-run-rendering",[](bool){fwc::syncRunRendering();Engine::get().flushVisuals();});
    listenForSettingChanges<bool>("always-show-windows",[](bool){Engine::get().refreshMarkers();});
    listenForSettingChanges<bool>("marker-left",[](bool){Engine::get().refreshMarkers();fwc::EditorWindows::get().refresh();});
    listenForSettingChanges<int64_t>("marker-decimals",[](int64_t){Engine::get().refreshMarkers();fwc::EditorWindows::get().refresh();});
    listenForSettingChanges<double>("marker-label-size",[](double){Engine::get().refreshMarkers();fwc::EditorWindows::get().refresh();});
    listenForSettingChanges<double>("marker-symbol-size",[](double){Engine::get().refreshMarkers();fwc::EditorWindows::get().refresh();});
    listenForSettingChanges<double>("replay-ms-threshold",[](double){
        Engine::get().advanceReplayFeedback(0);
    });
    listenForKeybindSettingPresses("start-analysis",[](Keybind const&,bool down,bool repeat,double){
        if(down&&!repeat){auto r=Engine::get().start();if(!r)FLAlertLayer::create("FW Counter",r.unwrapErr(),"OK")->show();}
    });
    listenForKeybindSettingPresses("stop-analysis",[](Keybind const&,bool down,bool repeat,double){if(down&&!repeat)Engine::get().stop();});
    listenForKeybindSettingPresses("debug-analysis",[](Keybind const&,bool down,bool repeat,double){if(down&&!repeat)Engine::get().toggleDebug();});
    listenForKeybindSettingPresses("record-checkpoint",[](Keybind const&,bool down,bool repeat,double){if(down&&!repeat)Engine::get().requestRecordingCheckpoint();});
    // Catch the remapped action even when native practice mode is still off.
    // The UI hook below also handles the vanilla shortcut and on-screen button.
    KeybindSettingPressedEvent("geode.custom-keybinds","place-checkpoint").listen(
        [](Keybind const&,bool down,bool repeat,double){
            if(down&&!repeat)Engine::get().requestRecordingCheckpoint();
        }).leak();
}
$on_game(Exiting){Engine::get().detach(Engine::get().layer);}
class $modify(FWCScheduler,CCScheduler){
    static void onModify(auto& self){
        auto priority=self.setHookPriorityBefore("cocos2d::CCScheduler::update","syzzi.click_between_frames");
        if(!priority&&Loader::get()->getInstalledMod("syzzi.click_between_frames"))log::error("FWC CBF scheduler priority: {}",priority.unwrapErr());
    }
    void update(float dt){
        auto& e=Engine::get();
        struct RenderBoundary {
            float seconds;
            ~RenderBoundary(){
                fwc::syncRunRendering();Engine::get().flushVisuals();Engine::get().advanceReplayFeedback(seconds);
                fwc::EditorWindows::get().refreshWhenReady();
            }
        } renderBoundary{dt};
        auto generation=e.sessionGeneration();
        auto* current=e.clocked()?e.syncActiveLayer():nullptr;
        e.enforceInputMode();
        fwc::syncRunRendering();e.flushVisuals();
        if(generation!=e.sessionGeneration())accumulator=0;
        if(!e.clocked()||!current||current->m_isPaused){accumulator=0;CCScheduler::update(dt);return;}
        if(e.cbfRecording()){
            accumulator=0;if(e.schedulerTransition())return;
            e.beforeCbfRecordingFrame();
            // Use native CBF's real frame window and input timestamps while
            // recording. Replaying/measurement still use the controlled clock.
            CCScheduler::update(dt);return;
        }
        generation=e.sessionGeneration();
        bool realtime=!e.resumingRecording()&&(e.recording||e.replaying||e.debug);
        int batch=int(Mod::get()->getSettingValue<int64_t>("batch"));
        if(realtime){double speed=e.running&&e.debug?e.debugSpeed():1.;accumulator+=std::clamp(double(dt),0.,.25)*speed;batch=std::min(60,int(std::floor(accumulator*240+1e-7)));}else accumulator=0;
        auto begin=std::chrono::steady_clock::now();
        for(int i=0;i<batch&&e.clocked()&&generation==e.sessionGeneration()&&e.owns(current);++i){
            if(e.schedulerTransition())break;
            bool priming=e.prepareClock();CCScheduler::update(static_cast<float>(e.schedulerStepFrames()/240.));e.finishClock();
            if(priming)--i; // first/resume callbacks are not gameplay ticks
            else if(realtime)accumulator=std::max(0.,accumulator-1./240.);
            if(e.pending())break;
            // Keep F7/F8 and the OS responsive, regardless of the batch setting.
            if(std::chrono::steady_clock::now()-begin>std::chrono::milliseconds(12))break;
        }
    }
};
// Only the two native random selectors consume a recorded draw. A shifted
// input can change the frame and order in which the selectors are visited.
class $modify(FWCRandom,EffectGameObject){
    void triggerObject(GJBaseGameLayer* game,int id,std::vector<int> const* keys){
        if(m_objectID==1912)Engine::get().randomTrigger(game,this);
        EffectGameObject::triggerObject(game,id,keys);
    }
};
class $modify(FWCAdvancedRandom,RandTriggerGameObject){
    void triggerObject(GJBaseGameLayer* game,int id,std::vector<int> const* keys){
        if(m_objectID==2068)Engine::get().randomTrigger(game,this);
        RandTriggerGameObject::triggerObject(game,id,keys);
    }
};
class $modify(FWCBase,GJBaseGameLayer){
    static void onModify(auto& self){
        (void)self.setHookPriorityBefore("GJBaseGameLayer::update","syzzi.click_between_frames");
        (void)self.setHookPriorityBefore("GJBaseGameLayer::handleButton","syzzi.click_between_frames");
        (void)self.setHookPriorityBefore("GJBaseGameLayer::processCommands","syzzi.click_between_frames");
        (void)self.setHookPriorityBefore("GJBaseGameLayer::processCommands","eclipse.eclipse-menu");
        (void)self.setHookPriority("GJBaseGameLayer::processQueuedButtons",Priority::VeryEarly);
    }
    void processCommands(float dt,bool half,bool last){
        auto& e=Engine::get();bool active=e.owns(PlayLayer::get())&&static_cast<GJBaseGameLayer*>(e.layer)==this;
        auto generation=e.sessionGeneration();
        if(active&&dt>0)e.enterInputPhase(fwc::InputPhase::CommandStart);
        GJBaseGameLayer::processCommands(dt,half,last);
        if(active&&dt>0&&generation==e.sessionGeneration()&&e.currentLayer())e.dispatchCbfBoundaryInputs();
        if(active&&dt>0&&generation==e.sessionGeneration()&&e.currentLayer())e.enterInputPhase(fwc::InputPhase::CommandEnd);
    }
    void processQueuedButtons(float dt,bool clear){
        auto& e=Engine::get();bool active=e.owns(PlayLayer::get())&&static_cast<GJBaseGameLayer*>(e.layer)==this;
        auto generation=e.sessionGeneration();
        if(active&&dt>0)e.enterInputPhase(fwc::InputPhase::Queue);
        GJBaseGameLayer::processQueuedButtons(dt,clear);
        if(active&&dt>0&&generation==e.sessionGeneration()&&e.currentLayer())e.enterInputPhase(fwc::InputPhase::QueueEnd);
    }
    void update(float dt){
        auto& e=Engine::get();
        auto* active=PlayLayer::get();
        if(active&&this==static_cast<GJBaseGameLayer*>(active))e.attach(active);
        if(e.currentLayer()&&this==static_cast<GJBaseGameLayer*>(e.layer)){
            if(!e.beforeTick())return;
            auto generation=e.sessionGeneration();
            inGameTick=true;
            GJBaseGameLayer::update(dt);
            inGameTick=false;
            if(e.sessionGeneration()==generation&&e.currentLayer())e.afterTick();
            return;
        }
        GJBaseGameLayer::update(dt);
    }
    void handleButton(bool down,int button,bool player1){
        auto& e=Engine::get();
        if(static_cast<GJBaseGameLayer*>(this)==static_cast<GJBaseGameLayer*>(e.layer)){
            if((e.running||e.replaying)&&!e.injecting&&!(e.cbfInput()&&inGameTick))return;
            if(e.cbfInput()&&!e.injecting&&!e.acceptCbfButton(down,button,player1))return;
            e.beginInputDispatch(player1);
            GJBaseGameLayer::handleButton(down,button,player1);
            e.endInputDispatch();
            return;
        }
        GJBaseGameLayer::handleButton(down,button,player1);
    }
};
class $modify(FWCGameplayCbfDelta,GJBaseGameLayer){
    static void onModify(auto& self){(void)self.setHookPriorityBefore("GJBaseGameLayer::getModifiedDelta","syzzi.click_between_frames");}
    double getModifiedDelta(float dt){
        auto& engine=Engine::get();auto* play=engine.currentLayer();
        bool controlled=engine.cbfInput()&&play&&static_cast<GJBaseGameLayer*>(play)==this&&PlayLayer::get()==play&&play->m_started&&!play->m_isPaused&&!play->m_playerDied&&play->m_player1&&!play->m_player1->m_isDead;
        fwc::CbfGameplayContext context(GameManager::sharedState(),controlled);
        return GJBaseGameLayer::getModifiedDelta(dt);
    }
};
// Below CBF so its step-queue builder sees the experiment's partial delta.
// Ordinary gameplay and every non-experimental tick keep the native result.
class $modify(FWCAlignmentDelta,GJBaseGameLayer){
    static void onModify(auto& self){
        (void)self.setHookPriorityAfter("GJBaseGameLayer::getModifiedDelta","syzzi.click_between_frames");
    }
    double getModifiedDelta(float dt){
        auto value=GJBaseGameLayer::getModifiedDelta(dt);auto& e=Engine::get();
        return static_cast<GJBaseGameLayer*>(e.currentLayer())==this?e.alignmentModifiedDelta(value):value;
    }
};
class $modify(FWCPlayer,PlayerObject){
    static void onModify(auto& self){
        (void)self.setHookPriority("PlayerObject::loadFromCheckpoint",Priority::VeryEarly);
        (void)self.setHookPriorityBefore("PlayerObject::loadFromCheckpoint","eclipse.eclipse-menu");
        auto priority=self.setHookPriorityBefore("PlayerObject::update","syzzi.click_between_frames");
        if(!priority&&Loader::get()->getInstalledMod("syzzi.click_between_frames"))log::error("FWC CBF player observer priority: {}",priority.unwrapErr());
    }
    void update(float dt){Engine::get().observeCbfPlayerUpdate(this,dt);PlayerObject::update(dt);}
    void loadFromCheckpoint(PlayerCheckpoint* point){
        auto& e=Engine::get();auto generation=e.sessionGeneration();e.beforePlayerCheckpointLoad(this,point);
        PlayerObject::loadFromCheckpoint(point);
        if(generation==e.sessionGeneration())e.afterPlayerCheckpointLoad(this,point);
    }
    bool pushButton(PlayerButton button){
        Engine::get().input(true,static_cast<int>(button),this);
        return PlayerObject::pushButton(button);
    }
    bool releaseButton(PlayerButton button){
        Engine::get().input(false,static_cast<int>(button),this);
        return PlayerObject::releaseButton(button);
    }
};
class $modify(FWCUI,UILayer){
    void onCheck(CCObject* sender){
        auto& engine=Engine::get();
        if(engine.recording&&engine.currentLayer()&&engine.layer==PlayLayer::get()){
            engine.requestRecordingCheckpoint();
            return;
        }
        UILayer::onCheck(sender);
    }
    void onPause(CCObject* sender){
        Engine::get().suppressRecording(true);UILayer::onPause(sender);Engine::get().suppressRecording(false);
    }
};
class $modify(FWCPlay,PlayLayer){
    bool init(GJGameLevel* level,bool dontCreateObjects){
        fwc::resetRunRendering();
        bool editorLevel=level&&level->m_levelType==GJLevelType::Editor;
        if(editorLevel)log::info("FWC editor play: entering native PlayLayer initialization");
        bool ready=PlayLayer::init(level,dontCreateObjects);
        if(editorLevel)log::info("FWC editor play: native PlayLayer initialization returned {}",ready);
        return ready;
    }
    static void onModify(auto& self){
        (void)self.setHookPriority("PlayLayer::destroyPlayer",Priority::VeryEarly);
        (void)self.setHookPriority("PlayLayer::loadFromCheckpoint",Priority::VeryEarly);
        (void)self.setHookPriority("PlayLayer::resetLevel",Priority::VeryEarly);
        (void)self.setHookPriority("PlayLayer::createCheckpoint",Priority::VeryEarly);
        (void)self.setHookPriority("PlayLayer::levelComplete",Priority::VeryEarly);
        (void)self.setHookPriority("PlayLayer::playEndAnimationToPos",Priority::VeryEarly);
        (void)self.setHookPriority("PlayLayer::playPlatformerEndAnimationToPos",Priority::VeryEarly);
        (void)self.setHookPriorityBefore("PlayLayer::resetLevel","eclipse.eclipse-menu");
        (void)self.setHookPriorityBefore("PlayLayer::resetLevel","kevadroz.practicecheckpointpermanence");
        (void)self.setHookPriorityBefore("PlayLayer::loadFromCheckpoint","kevadroz.practicecheckpointpermanence");
    }
    void loadFromCheckpoint(CheckpointObject* checkpoint){
        auto& e=Engine::get();auto generation=e.sessionGeneration();auto* target=e.checkpointForRestore(this,checkpoint);
        fwc::CheckpointInputGuard<Ref<PlayerCheckpoint>,PlayerCheckpoint> guard(e.controlsCheckpoint(this,target),target?target->m_player1Checkpoint:nullptr,target?target->m_player2Checkpoint:nullptr);
        PlayLayer::loadFromCheckpoint(target);
        if(generation==e.sessionGeneration())e.checkpointLoaded(this,target);
    }
    CheckpointObject* createCheckpoint(){
        auto& e=Engine::get();auto generation=e.sessionGeneration();
        auto* point=PlayLayer::createCheckpoint();
        if(generation==e.sessionGeneration())e.checkpointCreated(this,point);
        return point;
    }
    void destroyPlayer(PlayerObject* p,GameObject* object){
        if(this==Engine::get().layer)Engine::get().noteCollision(p,object);
        PlayLayer::destroyPlayer(p,object);
    }
    void startGame(){PlayLayer::startGame();Engine::get().attach(this);}
    void togglePracticeMode(bool enabled){
        PlayLayer::togglePracticeMode(enabled);
        auto& e=Engine::get();if(!enabled&&e.owns(this))e.clearReplayStatistics();
    }
    void resetLevel(){if(this==Engine::get().layer)Engine::get().beginReset();PlayLayer::resetLevel();if(this==Engine::get().layer)Engine::get().resetObserved();}
    void levelComplete(){
        auto& e=Engine::get();
        if(this==e.layer&&(e.running||e.replaying)){e.onComplete();return;}
        PlayLayer::levelComplete();if(this==e.layer)e.onComplete();
    }
    void playEndAnimationToPos(CCPoint position){
        auto& e=Engine::get();if(e.owns(this)&&e.onEndAnimation())return;
        PlayLayer::playEndAnimationToPos(position);
    }
    void playPlatformerEndAnimationToPos(CCPoint position,bool instant){
        auto& e=Engine::get();if(e.owns(this)&&e.onEndAnimation())return;
        PlayLayer::playPlatformerEndAnimationToPos(position,instant);
    }
    CheckpointObject* markCheckpoint(){
        if(this==Engine::get().layer&&Engine::get().suppressAutoCheckpoint())return nullptr;
        if(this==Engine::get().layer&&Engine::get().deferCheckpoint())return nullptr;
        if(this==Engine::get().layer&&!Engine::get().reserveRecordingCheckpoint())return nullptr;
        return PlayLayer::markCheckpoint();
    }
    void visit(){if(fwc::runDrawingSuppressed())return;PlayLayer::visit();}
    void onExit(){Engine::get().sceneExited(this);PlayLayer::onExit();}
    void onEnterTransitionDidFinish(){
        PlayLayer::onEnterTransitionDidFinish();Engine::get().attach(this);
        if(m_level&&m_level->m_levelType==GJLevelType::Editor)log::info("FWC editor play: gameplay scene entered");
    }
    void onQuit(){Engine::get().detach(this);PlayLayer::onQuit();}
};
class $modify(FWCEditor,LevelEditorLayer){
    bool init(GJGameLevel* level,bool noUI){
        fwc::resetRunRendering();
        if(!LevelEditorLayer::init(level,noUI))return false;
        if(!noUI)fwc::EditorWindows::get().attach(this);
        return true;
    }
    void updateVisibility(float dt) override{
        // An outgoing editor timer can fire after GD has cleared or replaced
        // its editor. shouldBlendColor reads that global editor unconditionally.
        if(LevelEditorLayer::get()!=this)return;
        LevelEditorLayer::updateVisibility(dt);
    }
};
class $modify(FWCGameLoading,GJGameLoadingLayer){
    static GJGameLoadingLayer* transitionToLoadingLayer(GJGameLevel* level,bool editor){
        // A paused PlayLayer receives onExit before Edit is pressed, so its
        // normal exit callback alone cannot release the session on this path.
        auto& engine=Engine::get();
        if(engine.layer)engine.detach(engine.layer);
        fwc::resetRunRendering();
        return GJGameLoadingLayer::transitionToLoadingLayer(level,editor);
    }
    void loadLevel(){
        log::info("FWC: old game layer unloaded, loading {}",m_editor?"editor":"gameplay");
        GJGameLoadingLayer::loadLevel();
    }
};
class $modify(FWCEditorPause,EditorPauseLayer){
    void onSaveAndPlay(CCObject* sender){
        auto& engine=Engine::get();
        if(engine.clocked())engine.detach(engine.layer);
        fwc::resetRunRendering();
        log::info("FWC Save and Play: entering native editor handler");
        EditorPauseLayer::onSaveAndPlay(sender);
        log::info("FWC Save and Play: native editor handler returned");
    }
};
class $modify(FWCPause,PauseLayer){
    struct Fields {WeakRef<CCMenuItemSpriteExtra> settingsButton;};
    void onResume(CCObject* sender){
        auto& e=Engine::get();
        e.suppressRecording(true);PauseLayer::onResume(sender);e.discardMenuInputs();e.suppressRecording(false);
    }
    void customSetup(){
        PauseLayer::customSetup();NodeIDs::provideFor(this);
        // 2.2091 uses the right-side menu for its music slider. Give the
        // two FW buttons independent bounds so installing node IDs cannot
        // reflow them under the native slider.
        auto* menu=CCMenu::create();
        menu->setID("fw-controls"_spr);
        auto win=CCDirector::sharedDirector()->getWinSize();
        menu->setPosition({win.width-96.f,win.height*.5f+68.f});
        addChild(menu,20);
        auto* label=CCLabelBMFont::create("FW","bigFont.fnt");label->setScale(.55f);
        auto* b=CCMenuItemSpriteExtra::create(CircleButtonSprite::create(label,CircleBaseColor::Green,CircleBaseSize::Medium),this,menu_selector(FWCPause::open));b->setID("fw-panel"_spr);menu->addChild(b);
        auto* settingsLabel=CCLabelBMFont::create("FW\nSET","bigFont.fnt");settingsLabel->setAlignment(kCCTextAlignmentCenter);settingsLabel->setScale(.30f);
        auto* settings=CCMenuItemSpriteExtra::create(CircleButtonSprite::create(settingsLabel,CircleBaseColor::Blue,CircleBaseSize::Medium),this,menu_selector(FWCPause::openModSettings));
        settings->setID("fw-settings"_spr);settings->setScale(.8f);menu->addChild(settings);m_fields->settingsButton=WeakRef<CCMenuItemSpriteExtra>(settings);
        refreshSettingsAvailability(0);schedule(schedule_selector(FWCPause::refreshSettingsAvailability),.1f);b->setPosition({0,0});settings->setPosition({0,-43});
    }
    void open(CCObject*){if(auto* panel=fwc::Panel::create(this))panel->show();}
    void openModSettings(CCObject*){
        auto& engine=Engine::get();engine.syncActiveLayer();
        auto result=engine.openSettings();if(!result)FLAlertLayer::create("FW Settings",result.unwrapErr(),"OK")->show();
    }
    void refreshSettingsAvailability(float){
        if(auto button=m_fields->settingsButton.lock()){
            auto& engine=Engine::get();bool enabled=!engine.running&&!engine.replaying;
            button->setEnabled(enabled);
            if(auto* image=typeinfo_cast<CCSprite*>(button->getNormalImage())){image->setColor(enabled?ccColor3B{255,255,255}:ccColor3B{100,100,100});image->setOpacity(enabled?255:140);}
        }
    }
};
