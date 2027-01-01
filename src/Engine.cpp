#include "GeodeFiles.hpp"
#include <fstream>
#include "Engine.hpp"
#include "CheckpointOrder.hpp"
#include "EditorWindows.hpp"
#include "Rendering.hpp"
#include "OutlinedLabel.hpp"
#include "InputModeGuard.hpp"
#include <Geode/utils/hash.hpp>
#include <Geode/utils/string.hpp>
#include <Geode/binding/EndLevelLayer.hpp>
#include <Geode/binding/StartPosObject.hpp>
#include <ctime>
#include <utility>
#include <Geode/ui/GeodeUI.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>

using namespace geode::prelude;
namespace fwc {
namespace {
// Verified against pushButton/releaseButton in the supported GD binary: the
// jump hold used by physics is distinct from m_holdingButtons' input map.
static_assert(offsetof(PlayerObject,m_jumpBuffered)==0x98d);
static_assert(offsetof(PlayerObject,m_stateRingJump)==0x98e);
static_assert(offsetof(PlayerObject,m_isDashing)==0x9ec);
static_assert(offsetof(PlayerObject,m_iconSprite)==0x740&&offsetof(PlayerObject,m_iconGlow)==0x758);
static_assert(offsetof(PlayerCheckpoint,m_jumpBuffered)==0x180);
static_assert(offsetof(PlayerCheckpoint,m_isDashing)==0x181);
double frequency(){static double f=[] { LARGE_INTEGER v{};QueryPerformanceFrequency(&v);return double(v.QuadPart);}();return f;}
double realClock(){LARGE_INTEGER v{};QueryPerformanceCounter(&v);return v.QuadPart/frequency();}
// GD 2.2091 Windows / bundled Cocos: the same Precision Fix clock CBF reads.
bool verifiedCocosClock(){
    static bool const verified=[]{

        wchar_t name[32768];
        auto length=GetModuleFileNameW(reinterpret_cast<HMODULE>(base::getCocos()),name,32768);
        if(!length||length>=32768)return false;
        std::ifstream file(std::filesystem::path(std::wstring(name,length)),std::ios::binary);
        if(!file)return false;
        std::string data{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
        return fwc::digest256(data).toString()=="79c2f6567e5851225520803f460c6c5f6f49a2eac9afb8f3bd88d4c5697bef4e";
    }();
    return verified;
}
void writeClock(double t){if(!verifiedCocosClock())return;reinterpret_cast<LARGE_INTEGER*>(base::getCocos()+0x1b2518)->QuadPart=static_cast<LONGLONG>(std::llround(t*frequency()));}
Holding actualHolding(PlayLayer* p){
    Holding held{};
    for(int i=0;i<2;++i)if(auto* player=i?p->m_player2:p->m_player1)
        for(int b=1;b<=3;++b){auto it=player->m_holdingButtons.find(b);held[i][b-1]=it!=player->m_holdingButtons.end()&&it->second;}
    return held;
}
bool dead(PlayLayer* p){return !p->m_player1||p->m_player1->m_isDead||(p->m_gameState.m_isDualMode&&p->m_player2&&p->m_player2->m_isDead);}
ButtonState buttonState(PlayerObject* p){
    ButtonState s;if(!p)return s;
    s.jumpBuffered=p->m_jumpBuffered;s.ringJump=p->m_stateRingJump;s.wasJumpBuffered=p->m_wasJumpBuffered;s.wasRobotJump=p->m_wasRobotJump;s.stateJumpBuffered=p->m_stateJumpBuffered;s.ringJump2=p->m_statePreJump;
    s.holdingLeft=p->m_holdingLeft;s.holdingRight=p->m_holdingRight;s.leftPressedFirst=p->m_leftPressedFirst;return s;
}
std::array<ButtonState,2> buttonStates(PlayLayer* p){return {buttonState(p->m_player1),buttonState(p->m_player2)};}
void applyButtons(PlayerObject* p,ButtonState const& s){
    p->m_jumpBuffered=s.jumpBuffered;p->m_stateRingJump=s.ringJump;
    p->m_wasJumpBuffered=s.wasJumpBuffered;p->m_wasRobotJump=s.wasRobotJump;
    p->m_stateJumpBuffered=s.stateJumpBuffered;p->m_statePreJump=s.ringJump2;
    p->m_holdingLeft=s.holdingLeft;p->m_holdingRight=s.holdingRight;p->m_leftPressedFirst=s.leftPressedFirst;
}
GameplayAvailability availability(PlayLayer* p){
    if(!p)return {};
    return {PlayLayer::get()==p,p->m_level&&p->m_player1&&p->m_objectLayer,p->isRunning(),p->m_isPaused};
}
}
std::string measurementMode(){
    auto mode=Mod::get()->getSavedValue<std::string>("measurement-mode","fast");
    if(mode=="cbf fast"||mode=="accurate"||mode=="optimize"||mode=="alignment")return mode;
    return "fast";
}
void setMeasurementMode(std::string const& mode){Mod::get()->setSavedValue("measurement-mode",mode);}
int measurementRadius(){return std::clamp(Mod::get()->getSavedValue<int>("measurement-radius",10),10,20);}
void setMeasurementRadius(int radius){Mod::get()->setSavedValue("measurement-radius",std::clamp(radius,10,20));}
bool showWideWindows(){return Mod::get()->getSavedValue<bool>("show-wide-windows",false);}
Config measurementConfig(){
    auto mode=measurementMode();
    bool cbf=mode=="cbf fast"||mode=="alignment";
    return {measurementRadius(),mode!="fast",cbf,mode=="accurate",mode=="optimize",false,false,
        cbf?int(Mod::get()->getSettingValue<int64_t>("cbf-bisection-steps")):CbfBisectionSteps};
}
Engine& Engine::get(){static Engine e;return e;}
Frame Engine::frame() const {
    if(!currentLayer())return 0;
    auto t=layer->m_gameState.m_levelTime;
    return std::isfinite(t)&&t>=0?static_cast<Frame>(std::llround(t*TPS)):0;
}
std::string Engine::levelHash() const {
    if(!currentLayer()||!layer->m_level)return {};
    return m_sceneLevelHash;
}
void Engine::attach(PlayLayer* p){
    // Pausing invokes PlayLayer::onExit and clears Cocos' running bit, while
    // keeping the active initialized level alive. FW must work in that state.
    if(!availability(p).ready())return;
    bindScene(p,owns(p),[this]{closeSession();},[this](PlayLayer* ready){
        m_layerRef.emplace(ready);
        macro={};profile={};selected.clear();m_profileExplicitlyLoaded=false;status="Choose or record a native macro";
        log::info("FWC attached active level '{}' (session {})",std::string(ready->m_level->m_levelName),sessionGeneration());
    });
}
void Engine::loadSessionData(){
    auto* live=syncActiveLayer();
    if(!live||!m_sceneLevelHash.empty())return;
    m_sceneLevelHash=fwc::digest256(std::string(live->m_level->m_levelString)).toString();
    m_sceneOverlayKey=EditorWindows::levelKey(live->m_level);
    auto saved=Mod::get()->getSavedValue<std::string>("selected-native-macro-"+m_sceneLevelHash,
        Mod::get()->getSavedValue<std::string>("selected-native-macro-scene-"+m_sceneOverlayKey,""));
    if(!saved.empty()){
        auto result=select(fs::path(utils::string::utf8ToWide(saved)));
        if(!result)status=result.unwrapErr();
    }
}
void Engine::detach(PlayLayer* p){
    unbindScene(p,[this]{closeSession();});
}
void Engine::sceneExited(PlayLayer* p){
    sceneExit(p,p&&PlayLayer::get()==p,p&&p->m_isPaused,[this]{closeSession();});
}
CheckpointObject* Engine::checkpointForRestore(PlayLayer* p,CheckpointObject* requested){
    auto* target=checkpointToLoad(m_internalReset,owns(p),m_anchor.checkpoint,requested);
    if(target!=requested)log::info("FWC internal restore redirected checkpoint {} to requested f{} checkpoint {}",fmt::ptr(requested),m_anchor.frame,fmt::ptr(target));
    if(auto* states=checkpointPlayers(p,target)){
        if(!m_internalReset||m_preparingTask)m_loadedPractice=WeakRef<CheckpointObject>(target);
        for(int i=0;i<2;++i)if(auto* player=i?p->m_player2:p->m_player1)restorePlayerInput(player,(*states)[i]);
    }
    return target;
}
bool Engine::controlsCheckpoint(PlayLayer* p,CheckpointObject* point) const{
    return checkpointPlayers(p,point)!=nullptr;
}
std::array<Engine::PlayerState,2> const* Engine::checkpointPlayers(PlayLayer* p,CheckpointObject* point) const{
    if(!owns(p)||!point)return nullptr;
    if(m_internalReset&&!m_preparingTask&&point==m_anchor.checkpoint)return &m_anchor.players;
    if((!recording&&!m_preparingTask)||(m_internalReset&&!m_preparingTask))return nullptr;
    auto it=m_practiceStates.find(point);
    if(it==m_practiceStates.end()||it->second.point.lock().data()!=point)return nullptr;
    return &it->second.players;
}
void Engine::checkpointCreated(PlayLayer* p,CheckpointObject* point){
    if(!recording||!owns(p)||!point||running||replaying||m_internalReset||dead(p))return;
    std::erase_if(m_practiceStates,[](auto const& entry){return !entry.second.point.lock();});
    PracticeState saved{WeakRef<CheckpointObject>(point),capturePlayers(),GameToolbox::getfast_srand(),p->m_extraDelta};saved.level.capture(p);saved.level.draws=m_drawCursor;
    m_practiceStates.insert_or_assign(point,std::move(saved));
}
void Engine::checkpointLoaded(PlayLayer* p,CheckpointObject* point){
    auto* states=checkpointPlayers(p,point);if(!states)return;
    for(int i=0;i<2;++i)if(auto* player=i?p->m_player2:p->m_player1)if(!restorePlayerState(player,(*states)[i])&&recording){status="Custom checkpoint dash rotation could not be restored";m_action=Action::RecordFailed;}
    if(!m_internalReset||m_preparingTask){
        auto const& saved=m_practiceStates.at(point);saved.level.restore(p);m_drawCursor=saved.level.draws;GameToolbox::fast_srand(saved.seed);p->m_extraDelta=saved.extraDelta;
    }
}
void Engine::beforePlayerCheckpointLoad(PlayerObject* player,PlayerCheckpoint* point){
    if(!currentLayer()||!player||!point)return;
    auto practice=m_loadedPractice.lock();auto* checkpoint=m_internalReset&&!m_preparingTask?m_anchor.checkpoint:practice.data();
    auto* states=checkpointPlayers(layer,checkpoint);if(!states)return;
    int index=player==layer->m_player1?0:player==layer->m_player2?1:-1;if(index<0)return;
    auto* expected=index?checkpoint->m_player2Checkpoint:checkpoint->m_player1Checkpoint;
    if(point!=expected)return;
    auto const& state=(*states)[index];if(state.owner!=player)return;restorePlayerInput(player,state);
    auto held=state.held.find(1);bool jumpHeld=held!=state.held.end()&&held->second;
    // This runs AFTER PlayLayer's UI-based overwrite, BEFORE the native
    // player's dash-restoration gate. No pushButton/phantom input is emitted.
    primeCheckpointInput(point,state.jumpBuffered,state.motion.m_isDashing,jumpHeld);
}
void Engine::afterPlayerCheckpointLoad(PlayerObject* player,PlayerCheckpoint* point){
    if(!currentLayer()||!player||!point)return;
    auto practice=m_loadedPractice.lock();auto* checkpoint=m_internalReset&&!m_preparingTask?m_anchor.checkpoint:practice.data();
    auto* states=checkpointPlayers(layer,checkpoint);if(!states)return;
    int index=player==layer->m_player1?0:player==layer->m_player2?1:-1;if(index<0)return;
    auto* expected=index?checkpoint->m_player2Checkpoint:checkpoint->m_player1Checkpoint;
    if(point!=expected)return;
    auto const& state=(*states)[index];
    if(player!=state.owner)return;
    if(!state.nativePoseReported&&(player->getPosition().getDistance(state.pose.position)>.0001f||player->getRotationX()!=state.pose.rotationX||player->getRotationY()!=state.pose.rotationY||player->m_yVelocity!=state.motion.m_yVelocity)){
        log::info("FWC custom checkpoint P{} corrects native load: position ({},{}) -> ({},{}), rotation ({},{}) -> ({},{}), vy {:.17g} -> {:.17g}",index+1,player->getPositionX(),player->getPositionY(),state.pose.position.x,state.pose.position.y,player->getRotationX(),player->getRotationY(),state.pose.rotationX,state.pose.rotationY,player->m_yVelocity,state.motion.m_yVelocity);
        state.nativePoseReported=true;
    }
    restorePlayerState(player,state);
}
PlayLayer* Engine::syncActiveLayer(){
    // Check the weak owner before reading GD's current pointer: expiring the
    // old owner may destroy it and clear that native pointer.
    if(m_layerRef)m_layerRef->valid();
    auto* active=PlayLayer::get();
    if(availability(active).ready()){
        attach(active);
        return currentLayer();
    }
    if(layer||clocked()||pending()||m_interval>0||m_cbfSaved)detach(layer);
    return nullptr;
}
void Engine::closeSession(){
    resetRunRendering();
    // A scene replacement can bypass onQuit. The old PlayLayer and its
    // children may already be gone when attach() discovers the replacement.
    // Revoke all scene access BEFORE stop/stopRecording: those paths save data
    // and restore global settings, but must not draw into the departing scene.
    // WeakRef::operator=(nullptr) drops the controller without releasing the
    // pool's retain in Geode 5. Destroy the actual weak owner at scene exit.
    m_layerRef.reset();
    std::exchange(m_markers,{});m_markerRows.clear();m_progressiveReplayMarkers=false;
    std::exchange(m_statusLabel,{});std::exchange(m_statistics,{});
    std::exchange(m_replayFrameLabel,{});std::exchange(m_replayMsLabel,{});m_replayFeedback.clear();
    if(recording)stopRecording();
    stop("Level closed");restoreSettings();
    m_sceneLevelHash.clear();m_sceneOverlayKey.clear();m_visualsDirty=false;m_replayStatisticsFinished.reset();m_replayStatistics.reset(0);
    m_resetting=false;m_internalReset=false;m_dispatchDepth=0;m_recordingSuppression=0;
    m_dispatchRecorded=false;m_nativePlayer1=true;m_warmup=0;m_dingReady=false;
    m_loadedPractice=nullptr;m_practiceStates.clear();m_preparingTask=false;m_checkpointRequested=false;m_placingCheckpoint=false;
}
Result<> Engine::prepareLivePlayer(bool respawn){
    if(!syncActiveLayer()){
        auto* active=PlayLayer::get();auto state=availability(active);
        log::warn("FWC start rejected: GD layer {}, initialized {}, Cocos running {}, paused {}, level {}, player {}, objects {}",fmt::ptr(active),state.initialized,state.running,state.paused,active&&active->m_level,active&&active->m_player1,active&&active->m_objectLayer);
        return Err("No active gameplay scene is ready; enter a level and open FW again");
    }
    if(clocked()){
        log::warn("FWC start rejected in session {}: recording {}, measuring {}, replaying {}",sessionGeneration(),recording,running,replaying);
        return Err("Stop the current recording/replay/measurement first (F7)");
    }
    loadSessionData();
    if(respawn&&(dead(layer)||layer->m_hasCompletedLevel||layer->m_levelEndAnimationStarted)){
        auto generation=sessionGeneration();
        m_preparingTask=true;m_internalReset=true;layer->resetLevel();m_internalReset=false;
        if(sessionGeneration()==generation&&currentLayer())if(auto checkpoint=m_loadedPractice.lock())checkpointLoaded(layer,checkpoint.data());
        m_preparingTask=false;m_loadedPractice=nullptr;
        if(sessionGeneration()!=generation||!currentLayer())return Err("The level changed while respawning; open FW in the current level");
        if(dead(layer))return Err("The player could not respawn; restart the current level and try again");
    }
    return Ok();
}
Result<> Engine::select(fs::path const& p){
    if(clocked())return Err("Stop recording or measuring before selecting a macro");
    auto r=readMacro(p);if(!r)return Err("{}",r.unwrapErr());
    macro=r.unwrap();selected=p;m_profileExplicitlyLoaded=false;
    m_progressiveReplayMarkers=false;m_replayStatistics.reset(0);
    if(macroSourceActive(macro)){
        Mod::get()->setSavedValue("selected-native-macro",fwc::pathText(p));
        Mod::get()->setSavedValue("selected-native-macro-"+levelHash(),fwc::pathText(p));
        if(!m_sceneOverlayKey.empty())Mod::get()->setSavedValue("selected-native-macro-scene-"+m_sceneOverlayKey,fwc::pathText(p));
    }
    profile={measurementConfig(),macroHash(macro),{},levelHash()};profile.results.resize(macro.inputs.size());
    for(std::size_t i=0;i<profile.results.size();++i)profile.results[i].index=i;
    if(!profile.config.optimize){auto cached=findProfile(macro,profile.config,profile.level);if(cached&&cached.unwrap())profile=*cached.unwrap();}
    status=macroSourceActive(macro)?fmt::format("{}: {} events{}",macro.name,macro.inputs.size(),macro.level==profile.level?"":" (edited level; separate results)"):"CBF macro archived: view/manage only; select or record a no-CBF macro";refreshMarkers();return Ok();
}
Result<> Engine::deleteMacro(fs::path const& p){
    if(clocked())return Err("Stop recording/replay/measurement before deleting a macro");
    std::error_code ec;
    auto root=fs::weakly_canonical(macroDirectory(),ec);if(ec)return Err("Cannot resolve the macro directory");
    auto path=fs::weakly_canonical(p,ec);
    if(ec||path.parent_path()!=root||!path.filename().string().ends_with(".fwmacro.json"))return Err("Only files inside this mod's macro directory can be deleted");
    bool selectedFile=!selected.empty()&&fs::equivalent(selected,path,ec);ec.clear();
    auto parsed=readMacro(path);
    auto global=Mod::get()->getSavedValue<std::string>("selected-native-macro","");
    bool savedGlobal=!global.empty()&&fs::equivalent(fs::path(utils::string::utf8ToWide(global)),path,ec);ec.clear();
    std::string levelKey=parsed?"selected-native-macro-"+parsed.unwrap().level:"";
    bool savedLevel=false;
    if(!levelKey.empty()){
        auto saved=Mod::get()->getSavedValue<std::string>(levelKey,"");
        savedLevel=!saved.empty()&&fs::equivalent(fs::path(utils::string::utf8ToWide(saved)),path,ec);ec.clear();
    }
    if(!fs::remove(path,ec)||ec)return Err("Could not delete macro: {}",ec?ec.message():"file not found");
    if(savedGlobal)Mod::get()->setSavedValue("selected-native-macro",std::string());
    if(savedLevel)Mod::get()->setSavedValue(levelKey,std::string());
    if(selectedFile){
        Mod::get()->setSavedValue("selected-native-macro-"+levelHash(),std::string());
        if(!m_sceneOverlayKey.empty())Mod::get()->setSavedValue("selected-native-macro-scene-"+m_sceneOverlayKey,std::string());
        selected.clear();macro={};profile={};refreshMarkers();
    }
    status="Macro deleted; saved measurement files kept";updateStatus();return Ok();
}
Result<fs::path> Engine::duplicateMacro(fs::path const& source){
    if(clocked())return Err("Stop the current task before duplicating a macro");
    auto read=readMacro(source);if(!read)return Err("{}",read.unwrapErr());
    auto copy=duplicateMacroData(read.unwrap());
    auto stamp=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    static unsigned serial=0;fs::path destination;std::error_code ec;
    do{destination=macroDirectory()/fmt::format("copy-{}-{}.fwmacro.json",stamp,++serial);}while(fs::exists(destination,ec)&&!ec);
    if(ec)return Err("Cannot check duplicate destination: {}",ec.message());
    auto saved=writeMacro(destination,copy);if(!saved)return Err("{}",saved.unwrapErr());
    return Ok(destination);
}
Result<> Engine::renameMacro(fs::path const& source,std::string const& name){
    if(clocked())return Err("Stop the current task before renaming a macro");
    std::error_code ec;auto root=fs::weakly_canonical(macroDirectory(),ec);if(ec)return Err("Cannot resolve the macro directory");
    auto path=fs::weakly_canonical(source,ec);
    if(ec||path.parent_path()!=root||!path.filename().string().ends_with(".fwmacro.json"))return Err("Only native macros in this mod's macro directory can be renamed");
    auto read=readMacro(path);if(!read)return Err("{}",read.unwrapErr());
    Macro renamed;try{renamed=renamedMacroData(read.unwrap(),name);}catch(std::exception const& error){return Err("{}",error.what());}
    auto saved=writeMacro(path,renamed);if(!saved)return saved;
    if(!selected.empty()&&fs::equivalent(selected,path,ec))macro.name=renamed.name;
    status="Renamed macro: "+renamed.name;updateStatus();return Ok();
}
Result<> Engine::configure(bool cbf){
    if(m_interval>0)return Err("A physics session is already active");
    auto* mod=Loader::get()->getLoadedMod("syzzi.click_between_frames");
    if(cbf&&!verifiedCocosClock())return Err("Unknown GD 2.2091 Cocos clock. CBF measurement is disabled for this build.");
    if(cbf&&!mod)return Err("CBF mode requires Click Between Frames with Precision Fix support");
    if(mod&&(!mod->hasSetting("soft-toggle")||!mod->hasSetting("click-on-steps")||!mod->hasSetting("precision-fix")))
        return Err("Unsupported CBF interface");
    if(auto error=m_physicsBypass.begin();!error.empty())return Err("{}",error);
    m_oldBetween=layer->m_clickBetweenSteps;m_oldClickOnSteps=layer->m_clickOnSteps;
    if(mod) {
        m_oldSoft=mod->getSettingValue<bool>("soft-toggle");m_oldSteps=mod->getSettingValue<bool>("click-on-steps");m_oldPrecision=mod->getSettingValue<bool>("precision-fix");
        m_hasBypass=mod->hasSetting("physics-bypass");
        if(m_hasBypass){m_oldBypass=mod->getSettingValue<bool>("physics-bypass");mod->setSettingValue<bool>("physics-bypass",false);}
        m_cbfSaved=true;mod->setSettingValue<bool>("soft-toggle",!cbf);
        if(cbf){mod->setSettingValue<bool>("click-on-steps",false);mod->setSettingValue<bool>("precision-fix",true);}
    }
    m_cbfEnabled=cbf;
    m_warmup=cbf?1:0;
    m_interval=CCDirector::sharedDirector()->getAnimationInterval();
    CCDirector::sharedDirector()->setAnimationInterval(1./TPS);
    m_oldSilent=layer->m_isSilent;
    m_oldTimeScale=CCScheduler::get()->getTimeScale();CCScheduler::get()->setTimeScale(1);
    layer->m_clickBetweenSteps=false;layer->m_clickOnSteps=false;
    m_clock=realClock();
    m_cbfClockBegin=0;m_cbfClockEnd=0;m_cbfPending.clear();m_cbfBoundaryInputs.clear();m_endpointTime.reset();
    return Ok();
}
void Engine::setCbf(bool enabled){
    if(m_cbfEnabled==enabled)return;
    if(auto* mod=Loader::get()->getLoadedMod("syzzi.click_between_frames"))mod->setSettingValue<bool>("soft-toggle",!enabled);
    if(layer){layer->m_clickBetweenSteps=false;layer->m_clickOnSteps=false;}
    m_cbfEnabled=enabled;layer->m_queuedButtons.clear();m_warmup=enabled?1:0;
}
void Engine::enforceInputMode(){
    if(!clocked()||!currentLayer()||m_interval<=0)return;
    if(auto failed=m_physicsBypass.enforce();!failed.empty()){
        stop("Cannot keep Physics Bypass disabled in "+failed);
        return;
    }
    // Other mods' keybinds can change CBF after configure(). In particular,
    // Eclipse permits the Frame Stepper and CBF toggles to share one key.
    // Repair before CBF's scheduler reads its switches, never inside a
    // setting-change listener (nested listeners can apply a stale value).
    if(auto* mod=Loader::get()->getLoadedMod("syzzi.click_between_frames")){
        auto read=[&](char const* key){return mod->getSettingValue<bool>(key);};
        auto write=[&](char const* key,bool expected){
            bool actual=mod->getSettingValue<bool>(key);
            log::warn("FWC input mode guard at f{} ({}): external {} changed to {}; restoring {} before physics",frame(),recording?"Record":replaying?"Replay":"Run",key,actual,expected);
            writeCbfTrace(matjson::makeObject({{"event","input-mode-corrected"},{"frame",frame()},{"setting",key},{"external-value",actual},{"expected-value",expected},{"expected-cbf",m_cbfEnabled}}));
            mod->setSettingValue<bool>(key,expected);
        };
        guardCbfMode(m_cbfEnabled,m_hasBypass,read,write);
    }
    // Native practice reset and separate CBS/COS keybinds may also re-enable
    // GD's own fractional input path. Native macros must stay integer-timed.
    if(layer->m_clickBetweenSteps||layer->m_clickOnSteps){
        log::warn("FWC input mode guard at f{}: native CBS/COS changed to {}/{}; restoring both OFF",frame(),layer->m_clickBetweenSteps,layer->m_clickOnSteps);
        layer->m_clickBetweenSteps=false;layer->m_clickOnSteps=false;
    }
}
void Engine::restoreSettings(){
    if(m_cbfSaved)if(auto* mod=Loader::get()->getLoadedMod("syzzi.click_between_frames")){
        mod->setSettingValue<bool>("soft-toggle",m_oldSoft);mod->setSettingValue<bool>("click-on-steps",m_oldSteps);mod->setSettingValue<bool>("precision-fix",m_oldPrecision);
        if(m_hasBypass)mod->setSettingValue<bool>("physics-bypass",m_oldBypass);
    }
    m_cbfSaved=false;m_cbfEnabled=false;m_hasBypass=false;
    if(auto failed=m_physicsBypass.restore();!failed.empty())
        log::error("FWC could not restore Physics Bypass for {}",failed);
    if(m_interval>0){CCDirector::sharedDirector()->setAnimationInterval(m_interval);CCScheduler::get()->setTimeScale(m_oldTimeScale);m_interval=0;writeClock(realClock());if(layer){layer->m_isSilent=m_oldSilent;layer->m_clickBetweenSteps=m_oldBetween;layer->m_clickOnSteps=m_oldClickOnSteps;}}
}
bool Engine::settingsOpen() const{
    auto popup=m_settingsPopup.lock();return popup&&popup->getParent();
}
Result<> Engine::openSettings(){
    if(running||replaying)return Err("Stop Run / Replay first (F7) before changing mod settings");
    if(settingsOpen())return Ok();
    auto* popup=geode::openSettingsPopup(Mod::get(),true);
    if(!popup)return Err("Could not open Frame Window Counter settings");
    m_settingsPopup=WeakRef<CCNode>(popup);return Ok();
}
RecordingBoundary Engine::recordingBoundary() const{
    auto* player=layer->m_player1;
    return {frame(),layer->m_gameState.m_levelTime,player->getPositionX(),player->getPositionY(),player->m_yVelocity};
}
bool Engine::recordingBoundaryMatches(RecordingBoundary const& expected) const{
    auto actual=recordingBoundary();
    return actual.frame==expected.frame&&std::abs(actual.time-expected.time)<1e-7&&
        std::abs(actual.x-expected.x)<.002f&&std::abs(actual.y-expected.y)<.002f&&
        std::abs(actual.velocityY-expected.velocityY)<1e-5;
}
void Engine::randomTrigger(GJBaseGameLayer* game,GameObject* trigger){
    if(game!=layer||!game->m_objects)return;
    bool resetDraw=m_captureInitialDraws||m_playInitialDraws;
    if(!resetDraw&&(!clocked()||m_resetting||m_internalReset))return;
    if(!recording&&!m_captureInitialDraws&&macro.draws.empty())return;
    // The native unique ID changes after reopening a level. The object
    // array index identifies the same placed object in the same revision.
    auto index=game->m_objects->indexOfObject(trigger);
    if(index>=game->m_objects->count())return;
    if(m_captureInitialDraws){
        m_initialDraws[int(index)].push_back({-1,GameToolbox::getfast_srand()});
    }else if(recording&&!resetDraw){
        auto& draws=m_recorder.macro.draws[int(index)];
        draws.push_back({frame(),GameToolbox::getfast_srand()});
        m_drawCursor[int(index)]=draws.size();
    }else{
        auto const& tape=recording?m_recorder.macro.draws:macro.draws;
        if(auto seed=nextDraw(tape,m_drawCursor,int(index)))GameToolbox::fast_srand(*seed);
    }
}
void Engine::resetWithRandomOrigin(){
    m_drawCursor.clear();
    m_playInitialDraws=true;
    layer->resetLevel();
    m_playInitialDraws=false;
}
void Engine::restoreRandomOrigin(){
    m_drawCursor=drawsBefore(macro.draws,macro.first);
    if(macro.origin){
        auto const& origin=*macro.origin;
        if(origin.levelSeeds){
            layer->m_randomSeed=origin.levelSeeds->random;
            layer->m_recordSeed=origin.levelSeeds->record;
            layer->m_replayRandSeed=origin.levelSeeds->replay;
        }
        GameToolbox::fast_srand(origin.seed);
    }else if(m_startSeed)GameToolbox::fast_srand(*m_startSeed);
}
void Engine::startRandomPlayback(Frame start){
    if(start==macro.first){
        if(!m_startSeed)m_startSeed=GameToolbox::getfast_srand();
        restoreRandomOrigin();
        return;
    }
    m_drawCursor=drawsBefore(macro.draws,start);
}
Result<> Engine::restoreMacroOrigin(){
    using Kind=RecordingOrigin::Kind;
    auto* currentStart=layer->m_startPosObject;
    auto* wantedStart=currentStart;
    auto* stack=layer->m_checkpointArray;
    if(!stack)return Err("The practice checkpoint stack is unavailable");
    m_runStart=nullptr;
    if(macro.origin&&macro.origin->kind==Kind::Level)wantedStart=nullptr;
    else if(macro.origin&&macro.origin->kind==Kind::StartPos){
        auto const& origin=*macro.origin;
        auto matches=[&](StartPosObject* point){
            return point&&point->getPositionX()==origin.startX&&point->getPositionY()==origin.startY;
        };
        if(!matches(wantedStart)){
            wantedStart=nullptr;
            if(layer->m_objects)for(auto* object:CCArrayExt<GameObject*>(layer->m_objects)){
                auto* point=typeinfo_cast<StartPosObject*>(object);
                if(matches(point)){
                    if(wantedStart)return Err("Multiple StartPos objects match this macro's origin");
                    wantedStart=point;
                }
            }
        }
        if(!wantedStart)return Err("The macro's recorded StartPos is missing");
    }else if(!macro.origin||macro.origin->kind==Kind::Checkpoint){
        for(auto* point:CCArrayExt<CheckpointObject*>(stack)){
            if(!point||std::llround(point->m_gameState.m_levelTime*TPS)!=macro.first)continue;
            if(macro.origin&&std::abs(point->m_gameState.m_levelTime-macro.origin->state.time)>1e-7)continue;
            if(auto it=m_practiceStates.find(point);macro.origin&&it!=m_practiceStates.end()){
                auto const& pos=it->second.players[0].pose.position;
                if(std::abs(pos.x-macro.origin->state.x)>=.002f||std::abs(pos.y-macro.origin->state.y)>=.002f)continue;
            }
            m_runStart=point;
        }
        if(macro.origin&&!m_runStart)return Err("The macro's original practice checkpoint is unavailable. Restore that checkpoint to Replay or continue recording.");
        if(!macro.origin&&macro.first==0){wantedStart=nullptr;m_runStart=nullptr;}
    }
    Ref<StartPosObject> previousStart(currentStart);
    Ref<CheckpointObject> previousStartCheckpoint;
    bool switched=wantedStart!=currentStart;
    if(switched){
        layer->setActiveStartPosObject(wantedStart);
        auto* point=std::exchange(layer->m_lastSavedCheckpoint,nullptr);
        if(point){previousStartCheckpoint=point;point->release();}
    }
    auto generation=sessionGeneration();
    auto fail=[&](std::string message)->Result<>{
        if(switched&&generation==sessionGeneration()&&currentLayer()){
            layer->setActiveStartPosObject(previousStart.data());
            auto* point=std::exchange(layer->m_lastSavedCheckpoint,previousStartCheckpoint.data());
            if(layer->m_lastSavedCheckpoint)layer->m_lastSavedCheckpoint->retain();
            if(point)point->release();
        }
        return Err(std::move(message));
    };
    m_startSeed=macro.origin?std::optional<std::uint64_t>(macro.origin->seed):std::nullopt;
    if(!rewindMeasurementStart()||dead(layer))return fail(fmt::format("Could not return to the macro origin at frame {}",macro.first));
    if(macro.origin){
        layer->m_extraDelta=macro.origin->extraDelta;
        if(!recordingBoundaryMatches(macro.origin->state))return fail(fmt::format("The respawn state differs from the macro origin at frame {}",macro.first));
    }
    return Ok();
}
Result<> Engine::record(bool newMacro){
    if(settingsOpen())return Err("Close FW Settings before starting a recording");
    auto ready=prepareLivePlayer(false);if(!ready)return ready;
    if(!newMacro&&!selected.empty()){
        auto source=readMacro(selected);
        if(!source)return Err("{}",source.unwrapErr());
        if(source.unwrap().finished)return Err("This macro reached level completion. Select New to create another recording.");
        if(source.unwrap().level!=levelHash())return Err("The level has changed since this macro was recorded. Select New to record this version.");
        auto replay=start(true);
        if(!replay)return replay;
        m_resumeRecording=true;
        m_resumeCursor=0;
        // Remove old practice markers through GD so backtracking cannot enter
        // an unrelated attempt. Keep the checkpoint used as the macro origin.
        auto* stack=layer->m_checkpointArray;
        auto generation=sessionGeneration();
        while(stack&&stack->count()&&stack->lastObject()!=m_runStart.data()){
            auto count=stack->count();
            layer->removeCheckpoint(false);
            if(generation!=sessionGeneration()||!currentLayer()||layer->m_checkpointArray!=stack||stack->count()>=count){
                stop("Could not prepare recording checkpoint stack");return Err("Cannot reset practice checkpoints");
            }
        }
        m_progressiveReplayMarkers=false;
        status="Returning to the saved recording position";updateStatus();
        return Ok();
    }
    if(auto setup=configure(false);!setup)return setup;
    auto generation=sessionGeneration();
    m_loadedPractice=nullptr;m_preparingTask=true;m_internalReset=true;
    layer->m_hasCompletedLevel=false;layer->m_levelEndAnimationStarted=false;
    layer->m_queuedButtons.clear();
    Ref<CheckpointObject> originPoint;
    if(layer->m_isPracticeMode&&layer->m_checkpointArray&&layer->m_checkpointArray->count())
        originPoint=static_cast<CheckpointObject*>(layer->m_checkpointArray->lastObject());
    m_initialDraws.clear();m_captureInitialDraws=!originPoint;
    layer->resetLevel();m_captureInitialDraws=false;m_internalReset=false;
    if(generation==sessionGeneration()&&currentLayer())if(auto point=m_loadedPractice.lock())checkpointLoaded(layer,point.data());
    m_preparingTask=false;m_loadedPractice=nullptr;
    if(generation!=sessionGeneration()||!currentLayer()||dead(layer)){
        restoreSettings();return Err("Could not respawn at the recording origin");
    }
    auto now=std::chrono::system_clock::now();
    auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    auto local=std::chrono::system_clock::to_time_t(now);
    std::tm date{};localtime_s(&date,&local);
    char dateText[32]{};std::strftime(dateText,sizeof(dateText),"%Y%m%d-%H-%M-%S",&date);
    Macro source;
    source.name=fmt::format("{}-{}",std::string(layer->m_level->m_levelName),dateText);
    source.level=levelHash();source.first=frame();source.last=source.first+1;
    source.initial=actualHolding(layer);source.initialButtons=buttonStates(layer);
    auto* start=layer->m_startPosObject;
    using Kind=RecordingOrigin::Kind;
    source.origin=RecordingOrigin{originPoint?Kind::Checkpoint:start?Kind::StartPos:Kind::Level,recordingBoundary(),
        start?start->getPositionX():0.f,start?start->getPositionY():0.f,GameToolbox::getfast_srand(),layer->m_extraDelta};
    source.origin->levelSeeds=LevelSeeds{layer->m_randomSeed,layer->m_recordSeed,layer->m_replayRandSeed};
    source.draws=std::move(m_initialDraws);
    m_drawCursor=drawsBefore(source.draws,source.first);
    source.recordEnd=source.origin->state;
    auto path=macroDirectory()/(std::to_string(stamp)+".fwmacro.json");
    auto written=writeMacro(path,source);
    if(!written){restoreSettings();return written;}
    m_recordOrigin=originPoint;
    auto begun=beginRecording(std::move(source),path);
    if(begun&&originPoint)checkpointCreated(layer,originPoint.data());
    return begun;
}
Result<> Engine::beginRecording(Macro source,fs::path const& path){
    try{
        m_recordSaver=std::make_unique<AsyncSave<Macro>>([path](Macro const& snapshot){
            auto result=writeMacro(path,snapshot);return result?std::string{}:result.unwrapErr();
        });
    }catch(std::exception const& e){
        m_recordOrigin=nullptr;restoreSettings();return Err("Cannot start recording autosave worker: {}",e.what());
    }
    m_recorder={};
    m_recorder.macro=std::move(source);
    m_recorder.macro.optimization.reset();
    selected=path;macro=m_recorder.macro;profile={};
    m_recordBoundary=recordingBoundary();
    m_profileExplicitlyLoaded=false;m_checkpointRequested=false;m_placingCheckpoint=false;
    m_progressiveReplayMarkers=false;clearReplayStatistics();
    recording=true;m_lastLiveFrame=frame();m_recordSaveCadence.reset(realClock());
    status="Recording no-CBF macro | Place Checkpoint / V: snapshot";refreshMarkers();updateStatus();
    return Ok();
}
Macro Engine::recordingSnapshot(bool completed) const{
    auto snapshot=m_recorder;
    snapshot.finish(completed?m_lastLiveFrame+1:m_recordBoundary.frame,completed);
    if(!completed){
        std::erase_if(snapshot.macro.inputs,[&](Input const& e){return e.frame>=m_recordBoundary.frame;});
        snapshot.macro.recordEnd=m_recordBoundary;
    }else snapshot.macro.recordEnd.reset();
    snapshot.macro.checkpoints.clear();
    if(!completed&&layer&&layer->m_checkpointArray){
        auto& points=snapshot.macro.checkpoints;
        for(auto* point:CCArrayExt<CheckpointObject*>(layer->m_checkpointArray)){
            auto it=m_practiceStates.find(point);
            if(it==m_practiceStates.end()||it->second.point.lock().data()!=point||!it->second.recorded)continue;
            auto const& b=*it->second.recorded;
            if(b.frame<snapshot.macro.first||b.frame>m_recordBoundary.frame)continue;
            while(!points.empty()&&points.back().frame>=b.frame)points.pop_back();
            points.push_back(b);
        }
        if(points.size()>CheckpointLimit)points.erase(points.begin(),points.end()-CheckpointLimit);
    }
    return std::move(snapshot.macro);
}
bool Engine::placeRecordingSnapshot(){
    if(!trimCheckpoints(true))return false;
    auto generation=sessionGeneration();
    m_placingCheckpoint=true;
    auto* point=layer->markCheckpoint();
    m_placingCheckpoint=false;
    if(generation!=sessionGeneration()||!currentLayer()||!point||(!recording&&!m_resumeRecording))return false;
    checkpointCreated(layer,point);
    auto saved=m_practiceStates.find(point);
    if(saved==m_practiceStates.end())return false;
    saved->second.recorded=recordingBoundary();
    return trimCheckpoints();
}
void Engine::finishRecordingResume(){
    auto const* target=macro.checkpoints.empty()?(macro.origin?&macro.origin->state:nullptr):&macro.checkpoints.back();
    auto end=target?target->frame:macro.first;
    if(!m_result||m_evidence.completion||m_frame!=end||m_referenceMismatch||
        (target&&!recordingBoundaryMatches(*target))){
        stop("Could not reproduce the saved recording position. The macro was kept.");return;
    }
    auto source=macro;
    truncateDraws(source.draws,m_drawCursor);
    auto path=selected;
    auto origin=m_runStart;
    if(!source.origin){
        // Legacy recordings have no persistent origin witness. Retain their
        // frame-based origin locator and record the exact new stop position.
        log::info("FWC continuing a legacy recording from frame {}",source.first);
    }
    stop("Reached the saved recording position");
    if(!currentLayer()){status="Could not start recording at the saved position";updateStatus();return;}
    if(auto setup=configure(false);!setup){status=setup.unwrapErr();updateStatus();return;}
    m_recordOrigin=origin;
    auto begun=beginRecording(std::move(source),path);
    if(!begun){status=begun.unwrapErr();updateStatus();return;}
    status=fmt::format("Recording continued at f{} | Place Checkpoint / V: snapshot",end);updateStatus();
}
void Engine::requestRecordingCheckpoint(){
    if(!recording||m_checkpointRequested||m_placingCheckpoint||!currentLayer()||layer->m_isPaused||dead(layer))return;
    m_checkpointRequested=true;status="Recording | custom snapshot checkpoint queued";updateStatus();
}
void Engine::stopRecording(bool completed){
    if(!recording)return;
    if(currentLayer()&&completed)m_lastLiveFrame=std::max(m_lastLiveFrame,frame()-1);
    m_checkpointRequested=false;
    macro=recordingSnapshot(completed);
    // Drain older writes before the final snapshot; an old worker must never
    // overwrite a finished recording, a duplicate or a new selected macro.
    std::string error;bool flushed=false;
    if(m_recordSaver){error=m_recordSaver->flush(macro);flushed=error.empty();m_recordSaver.reset();}
    if(!flushed){
        // m_recordSaver is drained/reset above. A failed background write gets
        // one final synchronous retry so a previous failure cannot lose edits.
        auto r=writeMacro(selected,macro);if(r)error.clear();else error=r.unwrapErr();
    }
    recording=false;m_recordOrigin=nullptr;restoreSettings();
    Mod::get()->setSavedValue("selected-native-macro",fwc::pathText(selected));
    Mod::get()->setSavedValue("selected-native-macro-"+macro.level,fwc::pathText(selected));
    if(!m_sceneOverlayKey.empty())Mod::get()->setSavedValue("selected-native-macro-scene-"+m_sceneOverlayKey,fwc::pathText(selected));
    profile={measurementConfig(),macroHash(macro),{},macro.level};profile.results.resize(macro.inputs.size());for(std::size_t i=0;i<profile.results.size();++i)profile.results[i].index=i;
    status=error.empty()?fmt::format("Saved {} native inputs{}",macro.inputs.size(),completed?" (completed)":""):error;updateStatus();refreshMarkers();
}
void Engine::input(bool down,int button,PlayerObject* p){
    if(!recording||pending()||injecting||m_internalReset||m_resetting||m_recordingSuppression||m_dispatchDepth==0||m_dispatchRecorded||!layer||!layer->m_started||layer->m_isPaused||dead(layer)||button<1||button>3)return;
    if(!p||(p!=layer->m_player1&&p!=layer->m_player2))return;
    if(!m_recorder.macro.cbf){
        auto* cbf=Loader::get()->getLoadedMod("syzzi.click_between_frames");
        if((cbf&&!cbf->getSettingValue<bool>("soft-toggle"))||layer->m_clickBetweenSteps||layer->m_clickOnSteps){
            status="Recording stopped: input mode changed during a native tick; fractional input cannot be stored as a no-CBF event";
            log::error("FWC {} at f{} phase {}",status,frame(),phaseName(m_inputPhase));m_action=Action::RecordFailed;return;
        }
    }
    // The native route can reach P1 even when its boolean is false in 1P
    // mode. Record the actual receiver; retain the route separately for replay.
    m_dispatchRecorded=true;
    Frame t=m_inTick?m_tickFrame:frame();
    double fraction=0;bool nativeBoundary=false;
    if(m_recorder.macro.cbf){
        auto time=m_cbfRecording.accepted(button,down,m_nativePlayer1,frame());
        if(!time){status="CBF recording stopped: "+time.unwrapErr();log::error("FWC {}",status);m_action=Action::RecordFailed;return;}
        t=time.unwrap().frame;fraction=time.unwrap().fraction;nativeBoundary=time.unwrap().nativeBoundary;
    }
    m_lastLiveFrame=t;
    auto pos=p->getPosition();
    Input event{t,down,p==layer->m_player2,button,pos.x,pos.y,m_nativePlayer1};
    event.fraction=fraction;event.phase=m_recorder.macro.cbf&&!nativeBoundary?InputPhase::TickStart:m_inTick?m_inputPhase:InputPhase::TickStart;
    event.reference=InputReference{layer->m_gameState.m_levelTime,p->m_yVelocity};
    m_recorder.enter(t);
    auto next=std::upper_bound(m_recorder.macro.inputs.begin(),m_recorder.macro.inputs.end(),t,[](Frame f,Input const& e){return f<e.frame;});
    bool backwards=next!=m_recorder.macro.inputs.begin()&&std::prev(next)->frame==t&&(m_recorder.macro.cbf?std::prev(next)->fraction>fraction:std::prev(next)->phase>event.phase);
    if(backwards||!std::isfinite(pos.x)||!std::isfinite(pos.y)||!std::isfinite(p->m_yVelocity)){
        stopRecording();status="Recording stopped: unsupported native input phase/state; previous events saved";updateStatus();return;
    }
    m_recorder.add(event);
}
void Engine::resetObserved(){
    m_playInitialDraws=false;
    m_resetting=true;
    m_checkpointRequested=false;
    m_cbfRecording.reset();m_cbfPending.clear();m_cbfBoundaryInputs.clear();m_endpointTime.reset();
    enforceInputMode();
    clearReplayStatistics();
    if(m_internalReset){m_resetting=false;return;}
    if(running||replaying){m_result=false;m_evidence.completion=false;stop("Measurement interrupted by an external reset");m_resetting=false;return;}
    m_resetting=false;
    if(recording){
        if(auto checkpoint=m_loadedPractice.lock())checkpointLoaded(layer,checkpoint.data());
        m_loadedPractice=nullptr;
        if(frame()==m_recorder.macro.first){
            m_drawCursor=drawsBefore(m_recorder.macro.draws,m_recorder.macro.first);
            if(auto const& origin=m_recorder.macro.origin){
                GameToolbox::fast_srand(origin->seed);
                if(origin->levelSeeds){
                    layer->m_randomSeed=origin->levelSeeds->random;
                    layer->m_recordSeed=origin->levelSeeds->record;
                    layer->m_replayRandSeed=origin->levelSeeds->replay;
                }
            }
        }
        truncateDraws(m_recorder.macro.draws,m_drawCursor);
        m_recorder.rewind();m_inTick=false;
        m_lastLiveFrame=frame();
        if(frame()<m_recorder.macro.first){
            status="Recording stopped: respawn was before the macro origin";
            m_action=Action::RecordFailed;
        }else m_recordBoundary=recordingBoundary();
    }
    refreshMarkers();
}
bool Engine::onEndAnimation(){
    if(!currentLayer())return false;
    auto action=endAnimationAction(running||m_resumeRecording,m_simulatingTick&&!(m_endpointTime&&pending()),m_internalReset);
    if(action==EndAnimationAction::Discard){
        writeCbfTrace(matjson::makeObject({{"event","ending-request-discarded"},{"input-number",m_input+1},{"frame",physicsTime()},{"attempt",m_completion.attempt}}));
        return true; // a prior attempt must not create new ending actions now
    }
    m_completion.arm(running||replaying,m_internalReset);
    // The request is the safe survival endpoint. Never enter native ending
    // code during Run: it can enqueue player actions and mutate world state
    // that outlive a checkpoint restore. Judge after the full fatal tick.
    if((running||replaying)&&m_simulatingTick&&!m_internalReset)m_evidence.completion=true;
    if(action==EndAnimationAction::CompleteTrial){
        writeCbfTrace(matjson::makeObject({{"event","ending-request-intercepted"},{"input-number",m_input+1},{"frame",physicsTime()},{"offset",m_offset},{"variant",m_variant},{"attempt",m_completion.attempt},{"player1",cbfPlayerState(layer->m_player1)},{"policy",CompletionPolicy}}));
        return true;
    }
    return false;
}
void Engine::onComplete(){
    if(recording)stopRecording(true);
    if(m_endpointTime&&pending())return;
    if(!currentLayer()||!m_completion.accepts(running||replaying,m_simulatingTick,m_internalReset))return;
    if(!m_evidence.completion)log::info("FWC accepted completion at f{} (attempt {}, outside physics {})",frame(),m_completion.attempt,!m_simulatingTick);
    m_evidence.completion=true;
    if(!m_simulatingTick&&!pending()){
        // Do not reset/commit inside a native Cocos callback. Let the outer
        // scheduler consume this evidence even if the level clock is frozen.
        if(!m_alignment)m_frame=frame();sampleReferencePath();
        if(auto outcome=currentOutcome(m_horizon)){m_result=*outcome;m_action=Action::TrialDone;}
    }
}
void Engine::noteCollision(PlayerObject* p,GameObject* object){
    if(!running||!m_simulatingTick||m_internalReset||!layer)return;
    if(m_endpointTime&&pending())return; // already judged at a CBF substep boundary
    if(object&&object==layer->m_anticheatSpike)return;
    if(p&&p!=layer->m_player1&&p!=layer->m_player2)return;
    if(p==layer->m_player2&&!layer->m_gameState.m_isDualMode)return;
    // Observe the death request before another mod can suppress the animation
    // or clear isDead. Native ignore-damage mechanics remain respected.
    if(layer->m_ignoreDamage||layer->m_isIgnoreDamageEnabled||(p&&p->m_ignoreDamage))return;
    if(pairActive()&&m_phase!=Phase::Advance&&m_offset==0&&m_pairY==0&&!m_evidence.collision){
        log::warn("FWC BASELINE FATAL CONTACT pair #{} at f{}: object ID {} unique {} at ({},{}), player ({},{}) vy {}",m_input+1,frame(),object?object->m_objectID:-1,object?object->m_uniqueID:-1,object?object->getPositionX():0,object?object->getPositionY():0,p?p->getPositionX():0,p?p->getPositionY():0,p?p->m_yVelocity:0);
    }
    m_evidence.collision=true;
    if(m_cbfTrace.is_open())writeCbfTrace(matjson::makeObject({{"event","collision"},{"index",m_input},{"input-number",m_input+1},{"frame",frame()},{"tick-frame",m_frame},{"offset",m_offset},{"variant",m_variant},{"object-id",object?object->m_objectID:-1},{"object-unique-id",object?object->m_uniqueID:-1},{"object-x",object?object->getPositionX():0},{"object-y",object?object->getPositionY():0},{"player",cbfPlayerState(p)}}));
}
Result<> Engine::start(bool replayOnly,bool debugStart){
    if(settingsOpen())return Err("Close FW Settings before starting Run / Replay");
    auto ready=prepareLivePlayer(!replayOnly);if(!ready)return ready;
    if(selected.empty())return Err("Select a macro in FW > Macros first");
    auto loaded=readMacro(selected);if(!loaded)return Err("{}",loaded.unwrapErr());macro=loaded.unwrap();
    if(!macroSourceActive(macro))return Err("CBF-recorded macros are temporarily inactive. Select or record a no-CBF macro. The existing file and results are kept; fractional inputs are not converted.");
    if(macro.version<3)log::warn("FWC legacy macro v{} has no native input phases; preserving legacy playback. Re-record with v1.4.0 to verify timing fidelity.",macro.version);
    m_referenceMismatch=false;
    if(macro.inputs.empty()&&!replayOnly)return Err("The macro has no inputs");
    auto cfg=measurementConfig();
    if(!replayOnly&&measurementMode()=="alignment")return startAlignment(debugStart);
    m_trialRejected=false;
    m_cbfCheckpointGate.reset(!replayOnly&&cfg.cbf&&cfg.freshCbf);
    bool useCbf=executionUsesCbf(replayOnly,cfg,macro);
    if(useCbf){auto bridge=m_cbfRecording.connect();if(!bridge)return Err("Cannot verify CBF playback: {}",bridge.unwrapErr());}
    m_prefixAudit.reset();m_integrityFailure=false;
    m_auditReferences=macro.level==levelHash()&&macro.cbf==useCbf;
    m_referencePath.clear();
    m_recoveryBudget.clear();m_originTrialsKey.clear();m_rebuilding=false;m_freshAnchor=false;m_prefixTrial.reset();m_runStart=nullptr;m_startSeed.reset();
    m_cbfCenters.clear();m_sourceBounds.clear();m_cbfRebuilt.clear();m_cbfReferenceSearch.reset();m_cbfReferenceInput=m_forceCbfSeedInput=std::numeric_limits<std::size_t>::max();m_comparisonPass=false;

    if(cfg.optimize&&!replayOnly&&canResumeOptimization(macro,cfg.radius,levelHash(),macroHash(macro),DefaultPathDistance)&&macro.optimization->finished)return Err("Optimize is already complete for this macro and F; duplicate or change F to start another pass");
    auto hash=macroHash(macro);bool sameMacro=profile.hash==hash;
    auto issue=profileResumeIssue(profile,hash,cfg,levelHash(),DefaultPathDistance);
    if(!replayOnly&&!cfg.optimize&&m_profileExplicitlyLoaded&&profile.config==cfg&&!issue.empty()){
        log::warn("FWC loaded profile cannot resume: {}; saved level {}, current level {}, saved solver {}, current solver {}",issue,profile.level,levelHash(),profile.solverVersion,SolverVersion);
        return Err("Loaded profile cannot hot-start: {}. Load matching results, or select the macro again for a fresh Run.",issue);
    }
    bool reuseCurrent=!replayOnly&&!cfg.optimize&&issue.empty();
    bool explicitResume=reuseCurrent&&m_profileExplicitlyLoaded;
    m_resumeLoadedAccurate=explicitResume&&cfg.accurate;
    if((replayOnly&&!sameMacro)||(!replayOnly&&!reuseCurrent)){
        profile={cfg,macroHash(macro),{},levelHash()};
        m_profileExplicitlyLoaded=false;
    }
    if((replayOnly?!sameMacro:!reuseCurrent)&&!cfg.optimize){
        auto cached=findProfile(macro,cfg,levelHash(),DefaultPathDistance);
        if(!cached)return Err("Saved profile is invalid: {}",cached.unwrapErr());
        if(cached.unwrap())profile=*cached.unwrap();
    }
    if(!replayOnly&&!cfg.optimize)log::info("FWC hot start: {} completed inputs retained, {} comparisons retained; source {}; config {}; distance {}; macro {}; level {}",std::count_if(profile.results.begin(),profile.results.end(),[](auto const& row){return row.complete;}),std::count_if(profile.results.begin(),profile.results.end(),[](auto const& row){return row.releaseComparison.has_value();}),explicitResume?"explicit Load":reuseCurrent?"current results":"matching cache",cfg.key(),DefaultPathDistance,hash,levelHash());
    if(profile.results.empty()){profile.results.resize(macro.inputs.size());for(std::size_t i=0;i<profile.results.size();++i)profile.results[i].index=i;}
    m_cbfCenters.assign(macro.inputs.size(),0);
    if(!replayOnly&&cfg.cbf)for(auto const& result:profile.results)m_cbfCenters.at(result.index)=result.referenceOffset;
    if(replayOnly)prepareDing();
    m_frame=frame();
    if(!replayOnly&&!cfg.optimize&&(m_frame<macro.first||m_frame>=macro.last))return Err("Current level time is outside this macro's recorded range");
    if(replayOnly)log::info("FWC Replay: no-CBF source policy; selected measurement mode {}, CBF {}",cfg.mode(),useCbf?"ON":"OFF");
    if(auto setup=configure(useCbf);!setup)return setup;
    if(useCbf){
        auto* cbf=Loader::get()->getLoadedMod("syzzi.click_between_frames");
        if(!cbf||!cbf->hasSetting("precision-fix")){restoreSettings();return Err("CBF fast requires Click Between Frames with Precision Fix support");}
        cbf->setSettingValue<bool>("click-on-steps",false);cbf->setSettingValue<bool>("precision-fix",true);
        log::info("FWC CBF route (Replay and Run): timestamped PlayerObject substeps; source CBF {}, {} / {} source events have non-tick-start phases",macro.cbf,std::count_if(macro.inputs.begin(),macro.inputs.end(),[](auto const& e){return e.phase!=InputPhase::TickStart;}),macro.inputs.size());
    }
    if(!layer->m_isPracticeMode)layer->togglePracticeMode(true);
    bool hasInitialDraws=std::any_of(macro.draws.begin(),macro.draws.end(),[](auto const& row){
        return !row.second.empty()&&row.second.front().frame==-1;
    });
    if(replayOnly||(hasInitialDraws&&frame()==macro.first)){auto origin=restoreMacroOrigin();if(!origin){m_runStart=nullptr;restoreSettings();return origin;}}
    if(cfg.optimize&&!replayOnly){auto origin=rewindOptimizeOrigin();if(!origin){restoreSettings();return origin;}m_auditReferences=false;}
    m_frame=frame();m_input=0;
    startRandomPlayback(m_frame);
    if(!replayOnly&&!m_runStart&&macro.first>0)for(auto* point:CCArrayExt<CheckpointObject*>(layer->m_checkpointArray))if(point&&std::llround(point->m_gameState.m_levelTime*TPS)==macro.first){m_runStart=point;break;}
    running=!replayOnly;replaying=replayOnly;debug=!replayOnly&&(debugStart||Mod::get()->getSettingValue<bool>("debug"));
    m_evidence={};m_completion.reset();m_simulatingTick=false;
    layer->m_hasCompletedLevel=false;layer->m_levelEndAnimationStarted=false;
    // Restore the logical holding state without injecting a phantom click.
    auto held=holdingBefore(macro,m_frame);
    for(int p=0;p<2;++p)if(auto* player=p?layer->m_player2:layer->m_player1){
        for(int b=1;b<=3;++b){
            bool differs=player->m_holdingButtons[b]!=held[p][b-1];player->m_holdingButtons[b]=held[p][b-1];
            // A held jump can have an already-consumed orb buffer. Do not
            // manufacture another buffer when the channel already matches.
            if(differs){if(b==1)player->m_jumpBuffered=held[p][0];else if(b==2)player->m_holdingLeft=held[p][1];else player->m_holdingRight=held[p][2];}
        }
        if(m_frame==macro.first&&macro.initialButtons)applyButtons(player,(*macro.initialButtons)[p]);
    }
    m_progressiveReplayMarkers=replayOnly;
    // Unloaded profiles also have one empty result slot per input.
    m_replayHasWindows=replayOnly&&std::any_of(profile.results.begin(),profile.results.end(),[&](auto const& row){
        return visibleMeasurement(row,profile.config.radius);
    });
    if(replayOnly){m_replayStatisticsFinished.reset();m_replayFeedback.clear();m_replayStatistics.reset(macro.inputs.size());m_phase=Phase::Advance;buildSchedule(false);status=useCbf?"Replaying CBF macro (legacy route enabled)":"Replaying no-CBF macro (CBF OFF, all modes)";}
    else {
        if(cfg.optimize){auto begun=beginOptimize();if(!begun)return begun;}
        if(cfg.accurate){
            m_previousAccurate=profile;
            auto stamp=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            static unsigned serial=0;
            m_accurateRun=AccurateRun{fmt::format("accurate-{}-{}",stamp,++serial),profile.hash,profile.level,cfg.radius,m_frame};
            m_accurateRun->pathDistance=DefaultPathDistance;
            m_accurateSeeding=true;
            if(!capture()){stop("Could not capture accurate run's starting checkpoint");return Err("Could not capture accurate run's starting checkpoint");}
            std::swap(m_accurateEntry,m_anchor);
            Config seed{cfg.radius,true,false};
            auto cached=findProfile(macro,seed,profile.level,DefaultPathDistance);
            if(!cached){stop(cached.unwrapErr());return Err("Invalid accurate filter cache: {}",cached.unwrapErr());}
            profile=cached.unwrap().value_or(Profile{seed,macroHash(macro),{},levelHash()});
            if(profile.results.empty()){profile.results.resize(macro.inputs.size());for(std::size_t i=0;i<profile.results.size();++i)profile.results[i].index=i;}
            m_accurateSeeding=true;
            m_accurateRun->seedConfig=profile.config;m_accurateRun->seed=profile.results;
            log::info("FWC accurate filter: {} {} cache",profile.config.key(),cached.unwrap()?"reusing":"creating");
            auto saved=writeAccurateRun(*m_accurateRun,macro);if(!saved){stop(saved.unwrapErr());return saved;}
        }
        if(!cfg.optimize){m_preparation=std::async(std::launch::async,[copy=macro,radius=cfg.radius,continuous=cfg.cbf&&macro.cbf]{return intervals(copy,radius,continuous);});m_action=Action::Prepare;status=fmt::format("Preparing intervals; {} saved inputs retained",std::count_if(profile.results.begin(),profile.results.end(),[](auto const& row){return row.complete;}));}
    }
    log::info("FWC {}: {} inputs, {}, CBF {}",replayOnly?"replay":"measurement",macro.inputs.size(),cfg.key(),m_cbfEnabled?"ON":"OFF");
    if(!replayOnly&&cfg.cbf)startCbfTrace();
    if(!replayOnly)publishEditorWindows();
    refreshMarkers();updateStatus();return Ok();
}
Result<> Engine::save(){
    if(m_alignment)return writeAlignmentTrace(m_alignment->id,m_alignment->data);
    if(running&&profile.solverVersion==SolverVersion)profile.pathDistance=DefaultPathDistance;
    if(m_optimize){
        m_optimize->trace["current-hash"]=macroHash(m_optimize->committed);
        auto trace=writeOptimizeTrace(m_optimize->traceId,m_optimize->trace);if(!trace)return trace;
        if(m_optimize->stage==OptimizeTask::Stage::Filtering&&!profile.config.optimize&&!profile.hash.empty()){
            auto cached=writeProfile(profile,m_optimize->committed);if(!cached)return cached;
            if(running)publishEditorWindows();
        }
        return writeMacro(selected,m_optimize->committed);
    }
    if(profile.config.optimize)return Ok();
    if(m_accurateRun){
        if(m_accurateSeeding){m_accurateRun->seedConfig=profile.config;m_accurateRun->seed=profile.results;}
        else m_accurateRun->pairs=profile.pairs;
        auto saved=writeAccurateRun(*m_accurateRun,macro);if(!saved)return saved;
    }
    if(profile.hash.empty()||profile.results.empty())return Ok();
    auto saved=writeProfile(profile,macro);if(saved&&running)publishEditorWindows();return saved;
}
void Engine::stop(std::string const& why){
    if(layer&&!currentLayer()){detach(layer);return;}
    if(recording)stopRecording();
    if(m_optimize){m_optimize->trace["stop-reason"]=why;m_optimize->trace["finished"]=m_optimize->committed.optimization&&m_optimize->committed.optimization->finished;}
    if(replaying&&m_replayHasWindows&&currentLayer()&&layer->m_isPracticeMode&&!m_resetting&&!m_internalReset)m_replayStatisticsFinished=m_replayStatistics.snapshot(profile.config);
    bool returnedToStart=false;
    if(m_optimize&&m_optimizeOrigin.checkpoint&&!m_inTick&&!m_simulatingTick&&!m_internalReset&&currentLayer()){
        returnedToStart=restoreOptimizeOrigin();
        if(!returnedToStart)log::warn("FWC optimize stop could not restore the original starting checkpoint");
    }
    bool was=running||replaying;
    std::string message=why;
    if(returnedToStart)message+="; returned to macro start";
    if(replaying&&m_referenceMismatch)message+="; recorded-path divergence was detected (see Geode log)";
    if(m_accurateRun)m_accurateRun->stopReason=why;
    if(m_alignment)m_alignment->data["stop-reason"]=why;
    if(running){auto r=save();if(!r){message="SAVE FAILED: "+r.unwrapErr();log::error("{}",message);}}
    writeCbfTrace(matjson::makeObject({{"event","stop"},{"reason",message},{"index",m_input},{"frame",m_frame}}));if(m_cbfTrace.is_open())m_cbfTrace.close();
    m_trialRejected=false;
    running=false;replaying=false;m_resumeRecording=false;debug=false;injecting=false;m_action=Action::None;m_inTick=false;m_simulatingTick=false;m_integer.reset();m_continuous.reset();m_work={};
    m_schedule.clear();m_scheduleCursor=0;m_bounds.clear();m_refined.clear();m_evidence={};m_completion.reset();m_preparation={};
    m_referencePath.clear();
    m_prefixTrial.reset();m_runStart=nullptr;m_startSeed.reset();m_rebuilding=false;m_freshAnchor=false;m_originTrialsKey.clear();m_recoveryBudget.clear();
    m_cbfCenters.clear();m_sourceBounds.clear();m_cbfRebuilt.clear();m_cbfReferenceSearch.reset();
    m_cbfPending.clear();m_cbfBoundaryInputs.clear();m_endpointTime.reset();m_cbfRecording.reset();
    m_prefixAudit.reset();m_integrityFailure=false;
    restoreSettings();
    if(was){status=message;log::info("FWC stopped: {}",message);if(layer)layer->m_queuedButtons.clear();}
    releaseAnchor();finishAlignmentTask();refreshMarkers();updateStatus();
    if(m_accurateEntry.checkpoint)m_accurateEntry.checkpoint->release();
    m_accurateEntry={};
    if(m_optimizeOrigin.checkpoint)m_optimizeOrigin.checkpoint->release();
    m_optimizeOrigin={};
    m_accurateRun.reset();m_accurateSeeding=false;m_previousAccurate={};m_pairPlan.reset();m_pairCursor=0;
    m_accurateDomains.clear();
    m_optimize.reset();
    m_pairPath.clear();m_pairPathCursor=0;m_pairPathChanged=false;
}
void Engine::releaseAnchor(){if(m_anchor.checkpoint)m_anchor.checkpoint->release();m_anchor={};m_freshAnchor=false;}
bool Engine::trimCheckpoints(bool reserveSlot){
    if(!currentLayer()||!layer->m_checkpointArray)return false;
    auto generation=sessionGeneration();auto* owner=layer;
    Ref<CCArray> stack(layer->m_checkpointArray);
    unsigned limit=CheckpointLimit-unsigned(reserveSlot);
    bool ok=trimCheckpointStack<Ref<CCObject>>(layer,limit,
        [&](CCObject* point){return point==m_anchor.checkpoint||point==m_accurateEntry.checkpoint||point==m_optimizeOrigin.checkpoint||(m_alignment&&point==m_alignment->origin.checkpoint)||point==m_runStart.data()||point==m_recordOrigin.data()||point==layer->m_lastSavedCheckpoint;},
        [&](CCObject* point){
            if(auto* checkpoint=typeinfo_cast<CheckpointObject*>(point))m_practiceStates.erase(checkpoint);
        },
        [&]{return generation==sessionGeneration()&&owns(owner);});
    if(!ok){log::error("FWC could not safely trim checkpoint stack to {}",limit);return false;}
    std::erase_if(m_practiceStates,[&](auto const& entry){return !entry.second.point.lock()||!stack->containsObject(entry.first);});
    return true;
}
bool Engine::capture(){
    if(!m_alignment&&(m_inTick||m_simulatingTick)){
        log::error("FWC refused a non-boundary measurement checkpoint");return false;
    }
    // Fresh origin probes share a witness family across their independently
    // recreated checkpoints. Do not hide an origin discrepancy by clearing
    // the audit at every probe; activation clears the old checkpoint family.
    if(m_originTrialsKey!=recoveryKey())m_prefixAudit.reset();
    releaseAnchor();
    // Native storeCheckpoint would otherwise evict index zero at 51,
    // even when it is a protected origin needed by the current task.
    if(!trimCheckpoints(true))return false;
    // Capture before native create/store side effects and without rounding
    // through PlayerCheckpoint. This is the actual unperturbed anchor state.
    auto players=capturePlayers();auto seed=GameToolbox::getfast_srand();auto extraDelta=layer->m_extraDelta;
    for(int i=0;i<2;++i)if((i==0||layer->m_gameState.m_isDualMode)&&!players[i].dashSprites.valid()){
        log::error("FWC checkpoint cannot capture unsupported dash rotation at f{} P{}",m_frame,i+1);return false;
    }
    TrialLayer<PlayLayer> level;level.capture(layer);level.draws=m_drawCursor;
    auto* cp=layer->createCheckpoint();if(!cp)return false;
    cp->retain();storePracticeCheckpoint(layer,cp);
    // m_lastSavedCheckpoint is GD's retained StartPos snapshot, not the tail
    // of the practice stack. Never alias it to our deletable practice CP.
    m_anchor.checkpoint=cp;m_anchor.frame=m_frame;m_anchor.tickTime=physicsTime();m_anchor.seed=seed;m_anchor.extraDelta=extraDelta;
    if(m_optimize)m_anchor.prefix=optimizationPrefixKey(macro,m_frame,levelHash());
    m_anchor.items.capture(layer->m_effectManager);
    m_anchor.level=std::move(level);
    m_anchor.players=std::move(players);
    m_practiceStates.insert_or_assign(cp,PracticeState{WeakRef<CheckpointObject>(cp),m_anchor.players,seed,extraDelta,m_anchor.level});
    traceCbfCheckpoint("checkpoint-created");
    return trimCheckpoints();
}
std::array<Engine::PlayerState,2> Engine::capturePlayers(){
    std::array<PlayerState,2> players;
    for(int i=0;i<2;++i)if(auto* p=i?layer->m_player2:layer->m_player1){
        auto& s=players[i];s.owner=p;s.held=p->m_holdingButtons;
        static_cast<ButtonState&>(s)=buttonState(p);
        s.motion.capture(p);s.pose.capture(p);s.collections.capture(p);s.dashSprites.capture(p);
    }
    return players;
}
void Engine::restorePlayerInput(PlayerObject* p,PlayerState const& s){
    if(p!=s.owner)return;
    p->m_holdingButtons=s.held;
    applyButtons(p,s);
}
bool Engine::restorePlayerState(PlayerObject* p,PlayerState const& s){
    if(p!=s.owner)return false;
    // Setters repair Cocos' transform caches. Reapply typed values afterward:
    // setPosition changes m_position and must not erase its separate saved value.
    s.pose.restore(p);s.motion.restore(p);s.collections.restore(p);
    bool valid=s.dashSprites.restore(p);
    if(!valid)log::error("FWC checkpoint dash icon/glow rotation restore failed at f{}",frame());
    return valid;
}
bool Engine::restore(){
    m_freshAnchor=false;
    if(!m_anchor.checkpoint)return false;
    m_endpointTime.reset();m_cbfPending.clear();m_cbfBoundaryInputs.clear();
    // Defer all resets to the outer scheduler, never recursively inside update.
    std::vector<CCNode*> endings;
    for(auto* child:CCArrayExt<CCNode*>(layer->getChildren()))if(typeinfo_cast<EndLevelLayer*>(child))endings.push_back(child);
    for(auto* n:endings)n->removeFromParentAndCleanup(true);
    m_simulatingTick=false;m_evidence={};m_completion.reset();
    layer->m_hasCompletedLevel=false;layer->m_levelEndAnimationStarted=false;
    layer->m_isPracticeMode=true;
    m_anchor.items.restore(layer->m_effectManager);
    layer->m_queuedButtons.clear();
    for(int i=0;i<2;++i)if(auto* player=i?layer->m_player2:layer->m_player1)restorePlayerInput(player,m_anchor.players[i]);
    // Native resetLevel loads checkpointArray->lastObject() before consulting
    // currentCheckpoint. The accurate filter may have created later anchors.
    // Temporarily put the selected checkpoint last without deleting any saved
    // checkpoint; restore the player's checkpoint stack immediately afterward.
    std::optional<std::vector<Ref<CCObject>>> checkpointOrder;
    if(layer->m_checkpointArray&&!layer->m_checkpointArray->containsObject(m_anchor.checkpoint))layer->m_checkpointArray->addObject(m_anchor.checkpoint);
    if(layer->m_checkpointArray&&layer->m_checkpointArray->lastObject()!=m_anchor.checkpoint){
        checkpointOrder=retainCheckpointOrder<Ref<CCObject>>(layer->m_checkpointArray);
        if(!checkpointOrder){log::error("FWC checkpoint stack contains a null object; restore cancelled");return false;}
        layer->m_checkpointArray->removeObject(m_anchor.checkpoint);
        layer->m_checkpointArray->addObject(m_anchor.checkpoint);
    }
    auto restoreGeneration=sessionGeneration();
    m_internalReset=true;layer->resetLevel();m_internalReset=false;
    if(restoreGeneration!=sessionGeneration()||!currentLayer())return false;
    if(checkpointOrder)restoreCheckpointOrder(layer->m_checkpointArray,*checkpointOrder);
    m_anchor.level.restore(layer);m_drawCursor=m_anchor.level.draws;
    if(layer->m_gameState.m_levelTime!=m_anchor.level.state.m_levelTime||layer->m_gameState.m_totalTime!=m_anchor.level.state.m_totalTime){
        log::error("FWC checkpoint clock restore changed the saved physics phase");return false;
    }
    layer->m_isPracticeMode=true;layer->m_levelEndAnimationStarted=false;layer->m_hasCompletedLevel=false;layer->m_playerDied=false;
    m_anchor.items.restore(layer->m_effectManager);
    bool valid=true;
    auto restoredFrame=frame();
    if(!m_alignment&&restoredFrame!=m_anchor.frame){log::error("FWC restore clock mismatch: checkpoint f{}, native f{}",m_anchor.frame,restoredFrame);valid=false;}
    for(int i=0;i<2;++i)if(auto* p=i?layer->m_player2:layer->m_player1){
        auto const& s=m_anchor.players[i];
        if(p!=s.owner){log::error("FWC checkpoint player identity changed at f{} P{}",m_anchor.frame,i+1);valid=false;continue;}
        if(!restorePlayerState(p,s)&&(i==0||layer->m_gameState.m_isDualMode))valid=false;
        auto field=s.motion.firstDifference(p);
        if(!field.empty()){log::error("FWC typed checkpoint restore failed at f{} P{} field {}",m_anchor.frame,i+1,field);valid=false;}
        if((i==0||layer->m_gameState.m_isDualMode)&&(p->getPosition().getDistance(s.pose.position)>.0001f||p->getRotationX()!=s.pose.rotationX||p->getRotationY()!=s.pose.rotationY||p->getScaleX()!=s.pose.scaleX||p->getScaleY()!=s.pose.scaleY||p->getSkewX()!=s.pose.skewX||p->getSkewY()!=s.pose.skewY)){
            log::error("FWC exact player pose restore failed at f{} P{}",m_anchor.frame,i+1);valid=false;
        }
    }
    layer->m_queuedButtons.clear();layer->m_resumeTimer=0;layer->m_extraDelta=m_anchor.extraDelta;GameToolbox::fast_srand(m_anchor.seed);m_frame=m_anchor.frame;m_inTick=false;
    if(m_alignment)m_alignment->time=m_anchor.tickTime;
    m_warmup=m_cbfEnabled?1:0;
    traceCbfCheckpoint(valid?"checkpoint-restored":"checkpoint-restore-failed");
    return valid;
}
void Engine::findInput(){
    if(m_optimize&&m_optimize->stage==OptimizeTask::Stage::Pair){findOptimizeInput();return;}
    if(m_accurateRun&&!m_accurateSeeding){findAccuratePair();return;}
    if(m_optimize){
        try{
            auto choice=optimizationChoice(macro,m_bounds,profile.results,profile.config.radius,macro.optimization->next);
            if(choice.action==OptimizationAction::Skip){skipOptimizeInputs();return;}
            if(choice.action==OptimizationAction::Measure){beginOptimizePair();return;}
            m_input=choice.seed;
            auto left=macro.inputs[m_input].frame+static_cast<Frame>(std::floor(m_bounds[m_input].left));
            if(left<m_frame&&!restoreEntry()){m_anchorFrame=left;requestRecovery("Optimize fast-filter checkpoint restore failed");return;}
            if(left<m_frame){m_anchorFrame=left;requestRecovery("Optimize fast-filter boundary was passed");return;}
        }
        catch(std::exception const& error){stop(error.what());return;}
    }
    while(m_input<macro.inputs.size()){
        auto const& b=m_bounds[m_input];
        auto left=checkpointBoundary(inputTime(macro.inputs[m_input],profile.config.cbf)+(m_cbfCenters.empty()?0:m_cbfCenters[m_input])+b.left,macro.first);
        if(b.effective&&measurementPending(m_input)&&left>=m_frame){
            if(profile.config.cbf&&!prepareCbfReference())return;
            left=checkpointBoundary(inputTime(macro.inputs[m_input],profile.config.cbf)+(m_cbfCenters.empty()?0:m_cbfCenters[m_input])+m_bounds[m_input].left,macro.first);
            m_anchorFrame=left;
            if(left<m_frame){requestRecovery("Legal CBF reference needs an earlier checkpoint; rebuilding from macro origin");return;}
            m_phase=Phase::Advance;setCbf(profile.config.cbf);buildSchedule(false);status=fmt::format("{}Advancing to input #{} checkpoint at f{}",m_accurateSeeding?"accurate: fast filter | ":"",m_input+1,left);updateStatus();return;
        }
        ++m_input;
    }
    if(m_optimize){beginOptimizePair();return;}
    if(m_accurateSeeding){beginAccuratePairs();return;}
    stop("Finished all reachable, unmeasured inputs");
}
void Engine::beginAccuratePairs(){
    try{
        m_accurateRun->planned=accuratePairs(macro,m_bounds,profile.results,profile.config.radius,m_accurateRun->start);
        m_accurateDomains.clear();
        m_pairPath.clear();m_pairPathCursor=0;m_pairPathChanged=false;
        for(std::size_t i=0;i<profile.results.size();++i)m_accurateDomains.push_back(accurateDomain(profile.results[i],m_bounds[i],profile.config.radius));
    }
    catch(std::exception const& e){stop(e.what());return;}
    auto seed=std::move(profile);
    m_accurateRun->seedConfig=seed.config;m_accurateRun->seed=seed.results;
    profile={Config{seed.config.radius,true,false,true},seed.hash,{},seed.level};
    profile.results.resize(macro.inputs.size());
    for(std::size_t i=0;i<macro.inputs.size();++i){
        auto& r=profile.results[i];r.index=i;r.complete=m_bounds[i].effective;
        if(r.complete)r.accurateWidth=2*profile.config.radius+1;
        auto const& old=seed.results[i];r.hasPosition=old.hasPosition;r.x=old.x;r.y=old.y;
        if(i<m_previousAccurate.results.size()){r.display=m_previousAccurate.results[i].display;r.customLabel=m_previousAccurate.results[i].customLabel;}
    }
    // A new experiment file is always created. Completed, compatible pairs
    // may be copied for hot start; an interrupted pair is never copied.
    if(m_previousAccurate.solverVersion==SolverVersion&&m_previousAccurate.accurateVersion==4&&m_resumeLoadedAccurate)for(auto const& pair:m_accurateRun->planned){
        auto old=std::find_if(m_previousAccurate.pairs.begin(),m_previousAccurate.pairs.end(),[&](auto const& p){return p.pair==pair;});
        if(old!=m_previousAccurate.pairs.end()&&old->baselineVerified&&old->xMask==m_accurateDomains[pair.first]&&old->yMask==(pair.second?m_accurateDomains[*pair.second]:std::vector<int>{})){profile.pairs.push_back(*old);applyPairWidths(profile.results,*old,profile.config.radius);}
    }
    m_accurateSeeding=false;m_accurateRun->seeding=false;m_pairCursor=0;
    // Persist the phase transition and planned domains before any native
    // checkpoint reset, so an interrupted preparation is not mistaken for
    // a completed accurate experiment or an unexplained empty filter file.
    auto saved=save();if(!saved){stop(saved.unwrapErr());return;}
    log::info("FWC accurate filter finished: {} retained input pairs; beginning pair measurement",m_accurateRun->planned.size());
    if(profile.pairs.size()==m_accurateRun->planned.size()){findAccuratePair();return;}
    // Keep physics callbacks out of the filter->pair transition, including
    // any reset callbacks issued by checkpoint mods during the rewind.
    m_phase=Phase::Advance;m_action=Action::FindInput;m_input=m_accurateRun->planned.front().first;m_offset=0;m_pairY=0;
    releaseAnchor();std::swap(m_anchor,m_accurateEntry);
    bool restored=restore();std::swap(m_anchor,m_accurateEntry);
    if(!restored){stop("Accurate filter finished, but the starting checkpoint could not be restored");return;}
    refreshMarkers();m_action=Action::FindInput;
}
void Engine::findAccuratePair(){
    while(m_pairCursor<m_accurateRun->planned.size()){
        auto const& pair=m_accurateRun->planned[m_pairCursor];
        bool done=std::any_of(profile.pairs.begin(),profile.pairs.end(),[&](auto const& p){return p.pair==pair;});
        if(done){++m_pairCursor;continue;}
        m_input=pair.first;m_anchorFrame=macro.inputs[m_input].frame+static_cast<Frame>(std::floor(m_bounds[m_input].left));
        if(m_anchorFrame<m_frame){requestRecovery("Accurate pair checkpoint boundary was passed; rebuilding from macro origin");return;}
        m_phase=Phase::Advance;setCbf(false);buildSchedule(false);
        status=fmt::format("accurate pair {}/{}: #{} -> {}, advancing to f{}",m_pairCursor+1,m_accurateRun->planned.size(),m_input+1,pair.second?fmt::format("#{}",*pair.second+1):"virtual",m_anchorFrame);updateStatus();return;
    }
    m_accurateRun->finished=true;stop("Accurate finished; pair R arrays and window minima saved");
}
void Engine::launchAccurate(int x,int y){
    m_pairPathCursor=0;m_pairPathChanged=false;
    m_offset=x;m_pairY=y;m_variant=0;m_horizon=pairHorizon(macro,currentPair(),y);m_action=Action::Restore;
    bool legal=(m_phase==Phase::OptimizeFirst||m_phase==Phase::OptimizeMidpoint)?trialTimingLegal(macro,m_input,x):pairTimingLegal(macro,currentPair(),x,y);
    if(!legal){
        log::info("FWC pair #{} x={:+} y={:+}: rejected because the requested times reverse input order or leave the recording",m_input+1,x,y);
        m_result=false;m_action=Action::TrialDone;
    }
}
void Engine::nextAccurateTrial(){
    if(auto offsets=m_pairPlan->next()){launchAccurate(offsets->first,offsets->second);return;}
    m_phase=Phase::AccurateVerify;launchAccurate(0,0);
}
void Engine::finishAccuratePair(){
    if(m_optimize){finishOptimizePair();return;}
    auto const& inputs=m_accurateRun->planned.at(m_pairCursor);
    PairMeasurement pair{inputs,m_pairPlan->r,accurateCalc(m_pairPlan->r,profile.config.radius),m_accurateRun->id,m_accurateDomains[inputs.first],inputs.second?m_accurateDomains[*inputs.second]:std::vector<int>{},true};
    pair.rows=m_pairPlan->rows;
    profile.pairs.push_back(pair);applyPairWidths(profile.results,pair,profile.config.radius);
    auto saved=save();if(!saved){stop(saved.unwrapErr());return;}
    log::info("FWC accurate saved pair #{} -> {}: ({}, {})",pair.pair.first+1,pair.pair.second?fmt::format("#{}",*pair.pair.second+1):"virtual",pair.value.f1,pair.value.f2);
    refreshMarkers();
    m_pairPlan.reset();++m_pairCursor;m_phase=Phase::Advance;
    if(m_pairCursor==m_accurateRun->planned.size()){findAccuratePair();return;}
    if(!restore()){findAccuratePair();if(running&&m_action!=Action::Recover)requestRecovery("Accurate pair saved, but its checkpoint restore failed");return;}
    m_action=Action::FindInput;
}
void Engine::anchored(){
    if(m_optimize&&m_optimize->stage==OptimizeTask::Stage::Rebasing){
        if(!capture()){stop("Could not capture the widened optimize reference checkpoint");return;}
        m_rebuilding=false;m_freshAnchor=true;nextOptimizeReference();return;
    }
    if(m_rebuilding&&finishRebuiltAnchor())return;
    if(m_optimize&&m_optimize->stage==OptimizeTask::Stage::Positioning){finishOptimizeFrontier();return;}
    bool reused=m_optimize&&m_optimize->stage==OptimizeTask::Stage::Pair;
    if(reused&&!useOptimizeFrontier()){stop("Optimize checkpoint does not match the committed prefix");return;}
    if(!reused&&!m_freshAnchor&&!capture()){stop("Could not create the measurement checkpoint");return;}
    m_freshAnchor=true;m_referencePath.clear();
    if(pairActive()){
        m_pairPath.clear();
        m_phase=Phase::AccurateBaseline;launchAccurate(0,0);return;
    }
    m_comparisonPass=comparisonEnabled()&&macro.inputs[m_input].down&&profile.results[m_input].complete;
    m_work={};m_work.index=m_input;m_work.referenceOffset=m_cbfCenters.empty()?0:m_cbfCenters[m_input];
    m_phase=profile.config.cbf&&m_work.referenceOffset!=profile.results[m_input].referenceOffset?Phase::CbfRebase:Phase::Baseline;
    setCbf(cbfSeedEnabled());launch(0);
}
void Engine::buildSchedule(bool trial){
    m_scheduleCursor=0;
    // A reference may move the current input past its original time and past
    // the new checkpoint boundary. Keep THAT pending event at its local time
    // during advance too; do not fire its old timestamp before the snapshot.
    // Earlier inputs retain their accepted reference corrections.
    auto target=trial||(running&&cbfAdjusted())?std::optional(m_input):std::nullopt;
    auto centers=running?verifiedPrefixCenters(m_cbfCenters,m_input):std::vector<double>{};
    auto releaseOffset=trial&&m_variant>=2?std::optional<double>(releaseSearchOffset(m_variant-2)):std::nullopt;
    m_cbfPending.clear();m_cbfBoundaryInputs.clear();
    bool pair=trial&&pairActive()&&m_phase!=Phase::OptimizeFirst;
    bool independentPair=pair&&m_phase!=Phase::OptimizeMidpoint;
    m_schedule=independentPair?pairSchedule(macro,m_frame,currentPair(),int(m_offset),m_pairY):
        trialSchedule(macro,m_frame,target,trial?m_offset:0,trial&&m_variant==1,m_cbfEnabled,centers,releaseOffset);
    if(trial){
        // A normal horizon can fall inside a packed group. In that case settle
        // its physics tick first, and collect a control path long enough for
        // shifted trials that need a later distance comparison.
        auto partner=pair?currentPair().second:std::nullopt;
        bool compareControl=recordingReference()||m_phase==Phase::AccurateVerify||m_phase==Phase::BaselineVerify;
        auto release=(!pair&&m_phase!=Phase::OptimizeFirst&&(compareControl||m_variant!=0)&&macro.inputs[m_input].down)?nextKind(macro,m_input,false):std::nullopt;
        double required=-INFINITY;
        for(auto const& item:m_schedule)if(item.index==m_input||item.index==partner||item.index==release){
            double latest=item.time;
            if(compareControl)latest+=m_bounds[item.index].right;
            required=std::max(required,latest);
        }
        required=std::min(required,std::nextafter(double(macro.last),-INFINITY));
        m_horizon=settledTrialHorizon(m_horizon,required,macro.last,physicsPhase());
    }
    if(trial&&m_cbfEnabled)addEndpointMarker(m_schedule,m_horizon,m_input,physicsPhase());
    if(m_alignment)std::erase_if(m_schedule,[&](auto const& input){return input.time<physicsTime();});
}
void Engine::launch(double offset,int variant){
    m_trialRejected=false;m_targetInputTrace=matjson::Value(nullptr);
    m_offset=offset;m_variant=variant;
    m_horizon=horizonTime(macro,m_input,m_cbfEnabled,offset);
    if(variant==1){
        // A linked release can share a timestamp, but must stay in its own
        // measurement range.
        if(auto r=nextKind(macro,m_input,false);r&&(offset<m_bounds[*r].left-1e-8||offset>m_bounds[*r].right+1e-8)){
            m_trialRejected=true;m_result=false;m_action=Action::TrialDone;return;
        }
    }
    if(!trialTimingLegal(macro,m_input,offset,variant==1,m_cbfEnabled,verifiedPrefixCenters(m_cbfCenters,m_input),variant>=2?std::optional<double>(releaseSearchOffset(variant-2)):std::nullopt)){
        m_trialRejected=true;m_result=false;m_action=Action::TrialDone;return;
    }
    m_action=Action::Restore;
}
bool Engine::shouldTryLinkedRelease() const{
    if(m_result||!macro.inputs[m_input].down||m_variant!=0||m_offset==0||!nextKind(macro,m_input,false))return false;
    if(m_trialRejected)return true;
    double until=m_horizon;
    if(m_evidence.collision)until=std::min(until,double(m_tickFrame)+physicsPhase()+1.);
    auto centers=verifiedPrefixCenters(m_cbfCenters,m_input);
    auto solo=trialSchedule(macro,m_anchor.frame,m_input,m_offset,false,m_cbfEnabled,centers);
    auto linked=trialSchedule(macro,m_anchor.frame,m_input,m_offset,true,m_cbfEnabled,centers);
    // Identical input history through the fatal physics step cannot be
    // rescued by a later release shift. Avoid replaying that same prefix.
    return !sameScheduleBefore(solo,linked,until);
}
void Engine::trialDone(){
    if(m_resumeRecording){finishRecordingResume();return;}
    if(m_alignment){if(m_cbfEnabled)traceCbfTrial();alignmentTrialDone();return;}
    if(m_cbfEnabled)traceCbfTrial();
    if(running&&m_cbfEnabled&&m_phase!=Phase::Advance&&!m_result&&!m_trialRejected&&(m_evidence.collision||dead(layer))&&failureBeforeInput(m_evidence.targetDispatched,double(std::max(m_frame,frame())),inputTime(macro.inputs[m_input],true),inputTime(macro.inputs[m_input],true)+(m_cbfCenters.empty()?0:m_cbfCenters[m_input])+m_offset)){
        auto reason=fmt::format("Macro prefix died at f{} BEFORE input #{} f{}; moving this {} cannot repair the earlier failure",frame(),m_input+1,macro.inputs[m_input].frame,macro.inputs[m_input].down?"click":"release");
        if(m_cbfRebuilt.contains(recoveryKey())){stop(reason+" (checkpoint already rebuilt from origin; completed windows kept)");return;}
        requestRecovery(reason);return;
    }
    if(m_phase==Phase::OptimizeRebase){finishOptimizeReference();return;}
    if(m_phase==Phase::CbfRebase){
        if(!m_result){nextCbfReference();return;}
        log::info("FWC CBF input #{} accepted new reference {:+}f; original macro retained",m_input+1,m_cbfCenters[m_input]);
        adoptCbfReference();
        if(!running)return;
        m_work.referenceOffset=m_cbfCenters[m_input];m_phase=Phase::Baseline;
        auto left=checkpointBoundary(inputTime(macro.inputs[m_input],true)+m_work.referenceOffset+m_bounds[m_input].left,macro.first);
        if(left!=m_anchor.frame){
            m_referencePath.clear();m_anchorFrame=left;launch(0);
            if(!replayTrialPrefix())stop("Could not place the accepted CBF reference's measurement checkpoint");
            return;
        }
        consume(true);return;
    }
    if(m_optimize&&m_phase==Phase::OptimizeFirst){m_optimize->firstPlan->accept(m_result);nextOptimizeFirst();return;}
    if(m_optimize&&m_phase==Phase::OptimizeMidpoint){finishOptimizeMidpoint();return;}
    if(pairActive())log::info("FWC {} trial pair {} {} #{} x={:+} y={:+}, game f{}, horizon {}, sent ({},{}), collision {}: {}",m_optimize?"optimize":"accurate",m_optimize?macro.optimization->next+1:m_pairCursor+1,m_phase==Phase::AccurateBaseline?"baseline":m_phase==Phase::AccurateVerify?"verify":m_pairPlan?m_pairPlan->stage():"advance",m_input+1,int(m_offset),m_pairY,frame(),m_horizon,m_evidence.targetDispatched,m_evidence.partnerDispatched,m_evidence.collision,m_result?"ALIVE":"DEAD");
    else log::info("FWC trial #{} {} offset {:+.5f}, variant {}, cursor {}, game f{}, horizon {}, target {}, collision {}, completion {}: {}",m_input+1,m_phase==Phase::Baseline?"baseline":"probe",m_offset,m_variant,m_frame,frame(),m_horizon,m_evidence.targetDispatched,m_evidence.collision,m_evidence.completion,m_result?"ALIVE":"DEAD");
    if(replaying){stop(m_result?"Replay reached the recorded end":"Replay died");return;}
    if(m_phase==Phase::Advance){
        if(m_optimize&&m_optimize->stage==OptimizeTask::Stage::Rebasing){stop("Optimize prefix died before the earliest legal reference checkpoint; earlier inputs need adjustment. Committed work kept");return;}
        requestRecovery("Original macro died while advancing to the measurement boundary");return;
    }
    if(pairActive()){
        if(m_phase!=Phase::AccurateBaseline&&m_offset==0&&m_pairY==0&&m_pairPathChanged){
            requestRecovery("Repeated (0,0) path changed");return;
        }
        if(m_phase==Phase::AccurateVerify){
            if(!m_result){requestRecovery("Repeated (0,0) baseline failed after grid");return;}
            finishAccuratePair();return;
        }
        if(m_phase==Phase::AccurateBaseline){
            if(!m_result){if(m_optimize)beginOptimizeReference("Original (0,0) pair baseline failed");else requestRecovery("Original (0,0) pair baseline failed");return;}
            auto const& pair=currentPair();
            if(m_optimize&&pair.second){beginOptimizeFirst();return;}
            m_pairPlan=std::make_unique<AccuratePlan>(m_bounds[pair.first],pair.second?std::optional(m_bounds[*pair.second]):std::nullopt,profile.config.radius,m_optimize?std::vector<int>{}:m_accurateDomains[pair.first]);
            m_phase=Phase::AccurateGrid;
        }else{
            if(int(m_offset)==0&&m_pairY==0&&!m_result){requestRecovery("(0,0) changed from alive to dead");return;}
            m_pairPlan->accept(m_result);
        }
        nextAccurateTrial();return;
    }
    if(m_comparisonPass){
        if(!m_result&&std::abs(m_offset)>1e-10&&nextComparisonRelease())return;
        consume(m_result);return;
    }
    if(shouldTryLinkedRelease()){
        launch(m_offset,1);return;
    }
    consume(m_result);
}
void Engine::consume(bool alive){
    if(m_phase==Phase::Baseline||m_phase==Phase::BaselineVerify){
        if(!alive){
            auto* p=layer->m_player1;
            log::error("FWC +0 failed: input {}, anchor {}, cursor {}, game frame {}, held {}, jumpBuffered {}, position ({}, {})",m_input+1,m_anchor.frame,m_frame,frame(),actualHolding(layer)[0][0],p?p->m_jumpBuffered:false,p?p->getPositionX():0,p?p->getPositionY():0);
            if(m_optimize)beginOptimizeReference("+0 fast filter baseline failed after earlier optimize changes");else requestRecovery("+0 baseline failed after checkpoint restore");return;
        }
        if(m_phase==Phase::Baseline&&!m_cbfEnabled){m_phase=Phase::BaselineVerify;launch(0);return;}
        if(profile.config.cbf&&profile.config.swa){
            m_continuous=std::make_unique<ContinuousPlan>(m_bounds[m_input],profile.config.radius,profile.config.bisectionSteps);
            m_phase=Phase::CbfSingle;nextContinuous();return;
        }
        if(profile.config.cbf&&!profile.config.swa&&maybeRefreshCbfCheckpoint(false,false))return;
        m_integer=std::make_unique<IntegerPlan>(m_bounds[m_input],profile.config.radius,profile.config.swa);
        // Multi-window CBF always uses an exhaustive integer seed. No display
        // override is ever allowed to become an oracle answer.
        if(!m_cbfCheckpointGate.enabled()&&!m_comparisonPass&&profile.config.cbf&&!profile.config.swa&&!macro.cbf&&!cbfAdjusted()&&m_forceCbfSeedInput!=m_input){
            Config seed{profile.config.radius,false,false};
            auto r=findProfile(macro,seed,profile.level);
            if(r&&r.unwrap()&&r.unwrap()->results[m_input].complete&&!r.unwrap()->results[m_input].ignored){
                m_work=r.unwrap()->results[m_input];m_work.display=profile.results[m_input].display;m_work.customLabel=profile.results[m_input].customLabel;m_work.complete=false;
                m_phase=Phase::Refine;setCbf(true);beginRefine();return;
            }
        }
        m_phase=Phase::Integer;nextInteger();return;
    }
    if(m_phase==Phase::Integer){m_integer->accept(alive);nextInteger();return;}
    if(m_phase==Phase::CbfSingle){
        m_continuous->accept(alive);
        if(m_cbfTrace.is_open()){
            auto state=m_continuous->progress();
            writeCbfTrace(matjson::makeObject({{"event","probe-outcome"},{"index",m_input},{"input-number",m_input+1},{"offset",m_offset},{"variant",m_variant},{"comparison",m_comparisonPass},{"alive",alive},{"endpoint",state.endpoint},{"side",state.side==0?"early":"late"},{"completed-bisections",state.iterations},{"early-alive",state.alive[0]},{"early-dead",state.dead[0]},{"late-alive",state.alive[1]},{"late-dead",state.dead[1]},{"wide",state.wide}}));
        }
        nextContinuous();return;
    }
    if(m_phase==Phase::Refine){
        if(m_iterations==-3){
            if(!alive){requestRecovery("CBF +0 baseline failed");return;}
            nextRefine();return;
        }
        if(m_iterations==-2){
            if(!alive){m_forceCbfSeedInput=m_input;requestRecovery("CBF seed midpoint failed; rebuilding its CBF reference and integer seed");return;}
            m_iterations=-1;launch(m_dead);return;
        }
        if(m_iterations==-1){
            if(alive){
                auto const& b=m_bounds[m_input];double bound=m_refineSide==0?b.left:b.right;
                if(std::abs(m_dead-bound)<1e-8){
                    auto& w=m_refined[m_refineWindow];if(m_refineSide==0){w.left=bound;w.openLeft=std::abs(bound+profile.config.radius)<1e-8;}else{w.right=bound;w.openRight=std::abs(bound-profile.config.radius)<1e-8;}
                    ++m_refineSide;nextRefine();return;
                }
                m_forceCbfSeedInput=m_input;requestRecovery("CBF seed bracket changed; rebuilding its CBF reference and integer seed");return;
            }
            if(m_refineSide==0)m_refined[m_refineWindow].openLeft=false;else m_refined[m_refineWindow].openRight=false;
            m_iterations=0;launch((m_alive+m_dead)/2);return;
        }
        if(alive)m_alive=m_offset;else m_dead=m_offset;
        if(++m_iterations<profile.config.bisectionSteps){launch((m_alive+m_dead)/2);return;}
        auto& w=m_refined[m_refineWindow];
        if(m_refineSide==0)w.left=(m_alive+m_dead)/2;else w.right=(m_alive+m_dead)/2;
        ++m_refineSide;nextRefine();
    }
}
void Engine::nextContinuous(){
    auto offset=m_continuous->next();
    if(maybeRefreshCbfCheckpoint(m_continuous->endpointsComplete(),m_continuous->wide()))return;
    if(offset){launch(*offset);return;}
    m_work.outcomes=m_continuous->outcomes;
    bool ignored=m_continuous->wide();
    if(!ignored){m_work.windows={m_continuous->window()};ignored=m_work.windows.front().width>profile.config.radius;}
    commit(ignored);
}
void Engine::nextInteger(){
    if(auto f=m_integer->next()){launch(*f);return;}
    m_work.outcomes=m_integer->outcomes;
    if(m_integer->wide()){commit(true);return;}
    m_work.windows=segments(m_work.outcomes,m_bounds[m_input],profile.config.radius);
    if(profile.config.cbf){
        if(!m_cbfCheckpointGate.enabled()&&!m_comparisonPass&&!profile.config.swa&&!macro.cbf&&!cbfAdjusted()&&m_forceCbfSeedInput!=m_input){
            Config seed{profile.config.radius,false,false};
            auto r=findProfile(macro,seed,profile.level);
            Profile p=r&&r.unwrap()?*r.unwrap():Profile{seed,profile.hash,{},profile.level};
            if(p.results.empty()){p.results.resize(macro.inputs.size());for(std::size_t i=0;i<p.results.size();++i)p.results[i].index=i;}
            p.results[m_input]=m_work;p.results[m_input].complete=true;
            p.pathDistance=DefaultPathDistance;
            auto saved=writeProfile(p,macro);if(!saved){stop(saved.unwrapErr());return;}
        }
        m_phase=Phase::Refine;setCbf(true);beginRefine();return;
    }
    if(profile.config.swa&&!m_work.windows.empty()&&m_work.windows.front().width>profile.config.radius){commit(true);return;}
    commit();
}
void Engine::beginRefine(){
    m_referencePath.clear();
    m_refined=m_work.windows;m_refineWindow=0;m_refineSide=0;
    // Each seed midpoint is first revalidated under CBF; a fast survivor is
    // not automatically a CBF survivor. Refuse a broken bracket.
    for(auto& w:m_refined)w.width=0;
    m_iterations=-3;launch(0);
    // A non-CBF integer seed is only a search hint. Build CBF's own unshifted
    // control from its actual origin, not from the seed's native-physics state.
    if(!macro.cbf&&!m_cbfCheckpointGate.enabled()&&!replayTrialPrefix())stop("Could not rebuild the CBF multi reference from the macro origin");
}
void Engine::nextRefine(){
    if(m_refineWindow>=m_refined.size()){
        m_work.windows=m_refined;
        // Continuous windows have duration, without the discrete +1 frame.
        for(auto& w:m_work.windows){
            // Boundary estimates must not exclude the separately observed +0
            // survivor when it lies within the final bisection uncertainty.
            if(w.original){w.left=std::min(w.left,0.);w.right=std::max(w.right,0.);}
            w.width=std::max(0.,w.right-w.left);w.original=w.left<=0&&w.right>=0;
        }
        if(profile.config.swa&&!m_work.windows.empty()&&m_work.windows.front().width>profile.config.radius){commit(true);return;}
        commit();return;
    }
    if(m_refineSide>=2){++m_refineWindow;m_refineSide=0;nextRefine();return;}
    auto const& seed=m_work.windows[m_refineWindow];
    auto& refined=m_refined[m_refineWindow];
    double edge=m_refineSide==0?seed.left:seed.right;
    auto const& b=m_bounds[m_input];
    double bound=m_refineSide==0?b.left:b.right;
    // A live clipped search endpoint is retained, never called a death.
    m_alive=(seed.left+seed.right)/2.;
    m_dead=std::abs(edge-bound)<1e-8?bound:m_refineSide==0?std::max(b.left,seed.left-1.):std::min(b.right,seed.right+1.);
    m_iterations=-2; // validate midpoint then the dead endpoint before bisection
    launch(m_alive);
}
void Engine::commit(bool ignored){
    if(m_alignment){commitAlignment(ignored);return;}
    bool originInput=m_originTrialsKey==recoveryKey();
    m_work.complete=true;m_work.ignored=ignored;m_work.display=profile.results[m_input].display;m_work.customLabel=profile.results[m_input].customLabel;m_work.referenceOffset=m_cbfCenters.empty()?0:m_cbfCenters[m_input];
    auto& row=profile.results[m_input];
    if(m_comparisonPass)row.releaseComparison=ReleaseComparison{ignored,m_work.outcomes,m_work.windows};
    else{
        row=m_work;
        if(comparisonEnabled()&&macro.inputs[m_input].down&&!nextKind(macro,m_input,false))row.releaseComparison=ReleaseComparison{ignored,m_work.outcomes,m_work.windows};
        if(comparisonEnabled()){
            auto original=profile.config;original.compareRelease=false;
            auto cached=findProfile(macro,original,profile.level,DefaultPathDistance);if(!cached){stop(cached.unwrapErr());return;}
            Profile base=cached.unwrap()?*cached.unwrap():Profile{original,profile.hash,{},profile.level};
            if(base.results.empty()){base.results.resize(macro.inputs.size());for(std::size_t i=0;i<base.results.size();++i)base.results[i].index=i;}
            if(profile.config.cbf)for(std::size_t i=0;i<=m_input;++i)if(base.results[i].referenceOffset!=profile.results[i].referenceOffset){
                for(std::size_t j=i;j<base.results.size();++j){base.results[j]=profile.results[j];base.results[j].releaseComparison.reset();}break;
            }
            base.results[m_input]=row;base.results[m_input].releaseComparison.reset();base.pathDistance=DefaultPathDistance;
            auto primarySaved=writeProfile(base,macro);if(!primarySaved){stop(primarySaved.unwrapErr());return;}
        }
    }
    auto saved=save();if(!saved){stop(saved.unwrapErr());return;}
    if(profile.config.cbf&&m_cbfTrace.is_open()){
        auto windows=matjson::Value::array();for(auto const& window:m_work.windows)windows.push(matjson::makeObject({{"left",window.left},{"right",window.right},{"width",window.width}}));
        writeCbfTrace(matjson::makeObject({{"event","window-saved"},{"index",m_input},{"input-number",m_input+1},{"ignored",ignored},{"comparison",m_comparisonPass},{"reference",m_work.referenceOffset},{"windows",windows},{"label",format(row,true,comparisonEnabled())},{"origin-rebuilt",m_cbfRebuilt.contains(recoveryKey())},{"origin-trials",originInput}}));
    }
    log::info("FWC saved input #{} at f{}: {}",m_input+1,macro.inputs[m_input].frame,format(row,profile.config.cbf,comparisonEnabled()));
    refreshMarkers();
    if(comparisonEnabled()&&macro.inputs[m_input].down&&!row.releaseComparison){
        m_comparisonPass=true;m_work={};m_work.index=m_input;m_work.referenceOffset=m_cbfCenters.empty()?0:m_cbfCenters[m_input];
        if(originInput)m_originTrialsKey=recoveryKey();
        m_referencePath.clear();
        m_phase=Phase::Baseline;setCbf(cbfSeedEnabled());launch(0);return;
    }
    m_comparisonPass=false;
    // Always restore the original anchor and advance using the macro. Never
    // advance from the final (possibly displaced) candidate's state.
    setCbf(profile.config.cbf);m_phase=Phase::Advance;
    if(originInput){
        if(!rewindMeasurementStart()){stop("Window saved, but could not return to the macro origin for the next input");return;}
        m_rebuilding=false;m_offset=0;m_variant=0;m_pairY=0;++m_input;m_action=Action::FindInput;return;
    }
    if(!restore()){requestRecovery("Checkpoint restore validation failed after saving input");return;}
    ++m_input;m_action=Action::FindInput;
}
bool Engine::schedulerTransition(){
    // A checkpoint boundary is a control transition, not a simulated tick.
    // Previously beforeTick skipped physics AFTER the scheduler/QPC advanced,
    // leaving CBF's lastFrameTime behind by one tick on the fresh baseline.
    if(m_action==Action::None&&m_resumeRecording){
        if(m_resumeCursor<macro.checkpoints.size()){
            auto const& point=macro.checkpoints[m_resumeCursor];
            if(m_frame>=point.frame){
                if(dead(layer)||!recordingBoundaryMatches(point)||!placeRecordingSnapshot()){
                    stop("Could not rebuild the recorded checkpoint. Macro kept.");return true;
                }
                ++m_resumeCursor;
            }
        }
        if(m_resumeCursor==macro.checkpoints.size()){
            m_result=!dead(layer);m_action=Action::TrialDone;
        }
    }
    if(m_action==Action::None&&running&&m_phase==Phase::Advance&&m_frame>=m_anchorFrame)m_action=Action::AtAnchor;
    if(m_action==Action::None)return false;
    auto action=m_action;m_action=Action::None;
    switch(action){
    case Action::AlignmentNext:nextAlignment();break;
    case Action::AlignmentAnchored:anchorAlignment();break;
    case Action::Prepare:
        if(m_preparation.wait_for(std::chrono::seconds(0))!=std::future_status::ready){m_action=Action::Prepare;break;}
        try{
            m_bounds=m_preparation.get();m_sourceBounds=m_bounds;
            if(profile.config.cbf)rebuildCbfBounds();
            m_action=Action::FindInput;
        }catch(std::exception const& e){stop(e.what());}
        break;
    case Action::FindInput:findInput();break;
    case Action::AtAnchor:anchored();break;
    case Action::TrialDone:trialDone();break;
    case Action::AuditFailed:{auto message=status;stop(message);break;}
    case Action::Recover:recoverInput();break;
    case Action::RecordFailed:{auto message=status;stopRecording();status=message;updateStatus();break;}
    case Action::OptimizePosition:positionOptimizeFrontier();break;
    case Action::OptimizeFilter:prepareOptimizeFilter();break;
    case Action::OptimizeRebasePosition:positionOptimizeReference();break;
    case Action::Restore:
        if(!m_freshAnchor&&m_originTrialsKey==recoveryKey()){if(!replayTrialPrefix())stop("Could not replay the macro origin for this trial");break;}
        if(!m_freshAnchor&&!restore()){requestRecovery("Checkpoint restore validation failed");break;}
        if(m_freshAnchor){
            // Checkpoint marker creation can consume RNG or touch caches.
            // Reapply the pre-placement values without resetting the world.
            m_anchor.level.restore(layer);m_drawCursor=m_anchor.level.draws;m_anchor.items.restore(layer->m_effectManager);
            for(int i=0;i<2;++i)if(auto* player=i?layer->m_player2:layer->m_player1)if(!restorePlayerState(player,m_anchor.players[i])&&(i==0||layer->m_gameState.m_isDualMode)){stop("Fresh checkpoint dash rotation restore failed; unfinished input discarded");return true;}
            GameToolbox::fast_srand(m_anchor.seed);layer->m_extraDelta=m_anchor.extraDelta;
        }
        m_freshAnchor=false;beginRestoredTrial();break;
    default:break;
    }
    return true;
}
bool Engine::prepareClock(){
    // CBF's pollEvents hook rearms firstFrame every time GD is unfocused.
    // This can happen midway through any trial, not just after a reset.
    auto native=m_cbfEnabled?m_cbfRecording.runtime():std::nullopt;
    bool nativeReady=native&&native->framePrimed;
    m_cbfPrimingTick=m_cbfEnabled&&layer&&cbfPrimeRequired(layer->m_started,m_warmup>0,nativeReady);
    if(m_cbfPrimingTick){
        m_warmup=std::max(m_warmup,1);
        // Keep ALL pre-existing action targets frozen, including moving world
        // objects. The API returns only targets it paused, so prior pauses are
        // respected when resumeTargets is called after this callback.
        m_primingActionManager=CCDirector::sharedDirector()->getActionManager();
        m_primingActionTargets=m_primingActionManager->pauseAllRunningActions();
        writeCbfTrace(matjson::makeObject({{"event","cbf-priming"},{"frame",frame()},{"index",m_input},{"native-frame-primed",nativeReady},{"native-splitting-enabled",native&&native->splittingEnabled},{"focused",GetFocus()!=nullptr},{"policy",CbfResumePolicy}}));
    }
    if(m_cbfEnabled){
        m_cbfClockBegin=m_cbfClockEnd;
        m_clock+=(m_cbfPrimingTick?1.:schedulerStepFrames())/TPS;writeClock(m_clock);
        m_cbfClockEnd=double(reinterpret_cast<LARGE_INTEGER*>(base::getCocos()+0x1b2518)->QuadPart)/frequency();
    }
    return m_cbfPrimingTick;
}
void Engine::finishClock(){
    // A newly reset StartPos may not have a scheduled gameplay update yet.
    // CBF's scheduler has captured our QPC now: complete only its queue/clock
    // priming explicitly if beforeTick did not consume the pending warmup.
    // Keep action targets paused until this control-only call is finished.
    if(m_cbfPrimingTick&&m_cbfEnabled&&currentLayer()&&!pending()&&m_warmup>0){
        if(auto native=m_cbfRecording.runtime();native){
            layer->m_queuedButtons.clear();auto extra=layer->m_extraDelta;
            auto modified=layer->getModifiedDelta(1.f/TPS);layer->m_extraDelta=extra;
            if(auto ready=m_cbfRecording.runtime();ready&&ready->framePrimed)m_warmup=0;
            writeCbfTrace(matjson::makeObject({{"event","cbf-explicit-control-prime"},{"frame",m_frame},{"modified-delta",modified},{"level-started",layer->m_started},{"level-player-died",layer->m_playerDied},{"editor-reference",GameManager::sharedState()->getEditorLayer()!=nullptr}}));
        }
    }
    if(m_primingActionManager&&m_primingActionTargets)m_primingActionManager->resumeTargets(m_primingActionTargets);
    m_primingActionTargets=nullptr;m_primingActionManager=nullptr;
    if(std::exchange(m_cbfPrimingTick,false)&&m_cbfEnabled&&currentLayer()&&!pending()){
        if(auto native=m_cbfRecording.runtime();!native||!native->framePrimed)
            rejectTrialIntegrity("CBF did not finish its control-only priming callback",matjson::makeObject({{"level-started",layer->m_started},{"level-player-died",layer->m_playerDied},{"editor-reference",GameManager::sharedState()->getEditorLayer()!=nullptr},{"warmup",m_warmup},{"native-level-time",layer->m_gameState.m_levelTime*TPS}}));
    }
}
void Engine::prepareDing(){
    m_dingReady=false;
    if(!Mod::get()->getSettingValue<bool>("replay-dings"))return;
    m_dingPath=fwc::pathText(Mod::get()->getResourcesDir()/"fw-ding.mp3");
    auto* audio=FMODAudioEngine::sharedEngine();
    if(audio&&!m_dingPath.empty()&&audio->preloadEffect(m_dingPath.c_str()))m_dingReady=true;
    else log::warn("FWC could not preload bundled ding audio: {}",m_dingPath);
}
void Engine::playWindowDing(std::size_t index){
    if(!replaying||!m_dingReady||!Mod::get()->getSettingValue<bool>("replay-dings")||index>=profile.results.size())return;
    auto const& measured=profile.results[index];
    if(!visibleMeasurement(measured,profile.config.radius))return;
    if(measured.index!=index)return;
    auto width=feedbackWidth(measured);if(!width)return;
    auto* audio=FMODAudioEngine::sharedEngine();if(!audio)return;
    // Native effect playback gives each event its own channel and inherits
    // the game's SFX volume. 1x preserves the supplied 5-6f recording exactly.
    audio->playEffect(m_dingPath.c_str(),static_cast<float>(windowStyle(*width).pitch),0.f,static_cast<float>(Mod::get()->getSettingValue<double>("ding-volume")));
}
void Engine::inject(Input const& e){injecting=true;layer->handleButton(e.down,e.button,e.nativePlayer1);injecting=false;}
void Engine::enterInputPhase(InputPhase phase,bool dispatch){
    m_inputPhase=phase;
    if(phase==InputPhase::CommandStart&&dispatch&&m_inTick&&clocked()&&!m_cbfEnabled&&++m_nativeStepCount>1&&!pending()){
        status="Multiple native physics steps in one 240 Hz tick; check TPS/physics bypass. Previous complete data saved.";
        log::error("FWC timing rejected at f{}: {} native steps in one update",frame(),m_nativeStepCount);m_action=Action::AuditFailed;return;
    }
    if(dispatch&&m_inTick&&m_simulatingTick&&(running||replaying)&&!m_cbfEnabled&&!pending())dispatchInputs(phase);
}
void Engine::auditPairPath(){
    if(!pairActive()||m_phase==Phase::Advance||m_offset!=0||m_pairY!=0||m_pairPathChanged)return;
    PairPath now;now.frame=m_frame;now.time=layer->m_gameState.m_levelTime;
    for(int i=0;i<2;++i)if(auto* player=i?layer->m_player2:layer->m_player1){
        auto pos=player->getPosition();now.players[i]={pos.x,pos.y,player->m_yVelocity,player->m_isUpsideDown,player->m_isOnGround,player->m_isDashing,player->m_jumpBuffered,player->m_stateRingJump};
        now.players[i].rotationX=player->getRotationX();now.players[i].rotationY=player->getRotationY();now.players[i].angularVelocity=player->m_rotationSpeed;
    }
    if(m_phase==Phase::AccurateBaseline){m_pairPath.push_back(now);return;}
    if(m_pairPathCursor>=m_pairPath.size())return;
    auto const& expected=m_pairPath[m_pairPathCursor++];
    for(int i=0;i<(layer->m_gameState.m_isDualMode?2:1);++i){
        auto const& a=expected.players[i];auto const& b=now.players[i];
        if(now.frame==expected.frame&&std::abs(now.time-expected.time)<=1e-8&&std::abs(a.x-b.x)<=.0001&&std::abs(a.y-b.y)<=.0001&&std::abs(a.velocity-b.velocity)<=1e-9&&a.upsideDown==b.upsideDown&&a.onGround==b.onGround&&a.dashing==b.dashing&&a.jump==b.jump&&a.ring==b.ring&&a.rotationX==b.rotationX&&a.rotationY==b.rotationY&&a.angularVelocity==b.angularVelocity)continue;
        m_pairPathChanged=true;
        log::warn("FWC baseline rotation expected ({},{}) angular velocity {}; actual ({},{}) angular velocity {}",a.rotationX,a.rotationY,a.angularVelocity,b.rotationX,b.rotationY,b.angularVelocity);
        log::warn("FWC FIRST REPEATED-BASELINE DIVERGENCE pair #{} P{} at f{} (baseline f{}), anchor f{}: expected pos ({:.12g},{:.12g}) vy {:.17g} time {:.17g} upside/ground/dash/jump/ring ({},{},{},{},{}); actual pos ({:.12g},{:.12g}) vy {:.17g} time {:.17g} flags ({},{},{},{},{})",m_input+1,i+1,now.frame,expected.frame,m_anchor.frame,a.x,a.y,a.velocity,expected.time,a.upsideDown,a.onGround,a.dashing,a.jump,a.ring,b.x,b.y,b.velocity,now.time,b.upsideDown,b.onGround,b.dashing,b.jump,b.ring);
        requestRecovery("Repeated baseline trajectory differs");
        return;
    }
}
void Engine::auditInput(Input const& e,std::size_t index){
    if(!m_auditReferences||m_referenceMismatch||m_cbfEnabled||!e.reference)return;
    bool original=replaying||m_phase==Phase::Advance||(m_offset==0&&m_variant==0&&(!m_accurateRun||m_accurateSeeding||m_pairY==0));
    if(!original)return;
    auto* player=e.player2?layer->m_player2:layer->m_player1;if(!player)return;
    auto pos=player->getPosition();double dx=pos.x-e.x,dy=pos.y-e.y;
    double dv=player->m_yVelocity-e.reference->velocityY,dt=layer->m_gameState.m_levelTime-e.reference->levelTime;
    if(std::abs(dx)<=.0001&&std::abs(dy)<=.0001&&std::abs(dv)<=1e-9&&std::abs(dt)<=1e-8)return;
    m_referenceMismatch=true;
    log::warn("FWC FIRST RECORDED-PATH DIVERGENCE input #{} f{} phase {}: delta position ({:.12g},{:.12g}), delta vy {:.17g}, delta level-time {:.17g}; expected ({:.12g},{:.12g}) vy {:.17g} time {:.17g}; actual ({:.12g},{:.12g}) vy {:.17g} time {:.17g}",index+1,m_frame,phaseName(e.phase),dx,dy,dv,dt,e.x,e.y,e.reference->velocityY,e.reference->levelTime,pos.x,pos.y,player->m_yVelocity,layer->m_gameState.m_levelTime);
    status=fmt::format("Recorded path differs at #{} f{} ({}); see first-divergence details in Geode log",index+1,m_frame,phaseName(e.phase));
    if(running)requestRecovery(status);
    if(m_resumeRecording)m_action=Action::AuditFailed;
    updateStatus();
}
void Engine::dispatchInputs(InputPhase phase){
    double end=physicsTime()+schedulerStepFrames();
    while(m_scheduleCursor<m_schedule.size()&&m_schedule[m_scheduleCursor].time<(m_cbfEnabled?end:end-1e-9)){
        auto item=m_schedule[m_scheduleCursor];auto const& e=macro.inputs[item.index];
        if(running&&m_phase!=Phase::Advance&&(m_cbfEnabled?item.time>m_horizon:item.time>=m_horizon))break;
        auto state=m_alignment?(item.time<physicsTime()?DispatchState::Missed:DispatchState::Due):inputDispatchState(item.time,item.phase,m_frame,phase,m_cbfEnabled);
        if(state==DispatchState::Future)break;
        if(state==DispatchState::Missed){stop("Native input phase was skipped; unfinished measurement discarded");return;}
        ++m_scheduleCursor;
        if(item.endpoint){
            // CBF uses this command only to simulate up to the exact horizon.
            // acceptCbfButton consumes it before GD can apply any input.
            queueCbfInput(item);continue;
        }
        if(m_optimize&&m_phase==Phase::OptimizeMidpoint){
            if(auto* player=e.player2?layer->m_player2:layer->m_player1){
                auto pos=player->getPosition();auto sample=e;sample.x=pos.x;sample.y=pos.y;
                sample.reference=InputReference{layer->m_gameState.m_levelTime,player->m_yVelocity};
                m_optimize->midpointSamples.insert_or_assign(item.index,std::move(sample));
            }
        }
        auditInput(e,item.index);
        if(pending())return;
        if(!m_cbfEnabled&&item.index==m_input&&!auditPrefix(PrefixStage::BeforeInput,item.time))return;
        if(running&&!m_cbfEnabled&&(m_phase==Phase::Baseline||m_phase==Phase::AccurateBaseline)&&item.index==m_input){
            if(auto* p=e.player2?layer->m_player2:layer->m_player1){auto pos=p->getPosition();m_work.hasPosition=true;m_work.x=pos.x;m_work.y=pos.y;}
            if(m_phase==Phase::AccurateBaseline){auto& result=profile.results[m_input];result.hasPosition=m_work.hasPosition;result.x=m_work.x;result.y=m_work.y;}
        }
        if(running&&!m_cbfEnabled&&m_phase!=Phase::Advance&&item.index==m_input)m_evidence.targetDispatched=true;
        if(pairActive()&&m_phase!=Phase::Advance&&currentPair().second==item.index)m_evidence.partnerDispatched=true;
        if(m_cbfEnabled){
            queueCbfInput(item);
        }else inject(e);
        if(replaying&&!m_resumeRecording&&!m_cbfEnabled){visitReplayWindow(item.index);playWindowDing(item.index);}
        if(pending())return;
    }
}
bool Engine::beforeTick(){
    m_simulatingTick=false;
    if(!layer)return true;
    enforceInputMode();
    updateStatisticsVisibility();
    if(clocked()&&!layer->m_started)return true;
    if(running||replaying)layer->m_resumeTimer=0;
    if(recording){
        if(pending())return false;
        if(dead(layer))return true;
        if(m_checkpointRequested){
            auto generation=sessionGeneration();
            if(!layer->m_isPracticeMode)layer->togglePracticeMode(true);
            if(generation!=sessionGeneration()||!currentLayer()||!recording)return true;
            m_checkpointRequested=false;
            bool placed=placeRecordingSnapshot();
            if(generation!=sessionGeneration()||!currentLayer()||!recording)return true;
            if(!placed){status="Recording | custom checkpoint placement failed";updateStatus();return true;}
            log::info("FWC V/custom checkpoint f{}: {} / {} native points; {} cached player pairs; fixed state {} bytes/player",frame(),layer->m_checkpointArray->count(),CheckpointLimit,m_practiceStates.size(),sizeof(PlayerState));
            status=fmt::format("Recording | custom snapshot f{} | {} / {} checkpoints | Place Checkpoint / V: add",frame(),layer->m_checkpointArray->count(),CheckpointLimit);updateStatus();
        }
        m_tickFrame=frame();m_inTick=true;m_inputPhase=InputPhase::TickStart;m_nativeStepCount=0;
        m_lastLiveFrame=m_tickFrame;
        if(!m_recorder.macro.origin&&m_tickFrame==m_recorder.macro.first&&m_recorder.macro.inputs.empty()){m_recorder.macro.initial=actualHolding(layer);m_recorder.macro.initialButtons=buttonStates(layer);}
        m_recorder.enter(m_tickFrame);
        if(m_recordSaver){
            auto error=m_recordSaver->error();
            if(!error.empty()){stopRecording();status="Recording autosave failed: "+error;updateStatus();return true;}
            if(m_recordSaveCadence.due(realClock()))m_recordSaver->submit(recordingSnapshot(false));
        }
        return true;
    }
    if(!running&&!replaying){if(auto markers=m_markers.lock())markers->setVisible(layer->m_isPracticeMode);return true;}
    if(pending())return false;
    if(m_warmup>0){
        // CBF intentionally ignores its first scheduler callback after reset.
        // Prime that callback while gameplay is skipped; do not consume a tick.
        layer->m_queuedButtons.clear();
        auto extra=layer->m_extraDelta;
        layer->getModifiedDelta(1.f/TPS);
        layer->m_extraDelta=extra;
        --m_warmup;return false;
    }
    if(running&&m_phase==Phase::Advance&&m_frame>=m_anchorFrame){m_action=Action::AtAnchor;return false;}
    sampleReferencePath();
    if(pending())return false;
    if((replaying&&m_frame>=macro.last)||(running&&m_phase!=Phase::Advance&&physicsTime()>=m_horizon)){
        if(auto outcome=currentOutcome(replaying?macro.last:m_horizon)){m_result=*outcome;m_action=Action::TrialDone;}return false;
    }
    layer->m_queuedButtons.clear();
    m_tickFrame=m_frame;m_inTick=true;m_simulatingTick=true;m_inputPhase=InputPhase::TickStart;m_nativeStepCount=0;
    if(m_cbfEnabled){m_cbfRecording.beginFrame(m_frame);if(!auditCbfFrameClock())return false;}
    if(!auditPrefix(PrefixStage::FrameStart,physicsTime()))return false;
    dispatchInputs(InputPhase::TickStart);
    return running||replaying;
}
void Engine::afterTick(){
    m_inTick=false;
    bool simulated=m_simulatingTick;m_simulatingTick=false;
    if(recording){
        auto end=frame();m_recorder.settle(end);m_lastLiveFrame=std::max(m_lastLiveFrame,end-1);
        if(!dead(layer)&&end>m_tickFrame)m_recordBoundary=recordingBoundary();
        return;
    }
    if((!running&&!replaying)||!simulated)return;
    if(pending())return;
    if(m_alignment&&m_phase==Phase::AlignmentPosition){
        if(!m_alignment->partialPhysicsSeen||!m_cbfPending.empty()||!m_cbfBoundaryInputs.empty()){
            log::error("FWC alignment +{:.2f}f failed: player update {}, delta {}, queued {}, boundary {}, level time {:.8f}f",
                schedulerStepFrames(),m_alignment->partialPhysicsSeen,m_alignment->partialPhysicsDelta,
                m_cbfPending.size(),m_cbfBoundaryInputs.size(),layer->m_gameState.m_levelTime*TPS);
            stop("Alignment did not execute a complete verified partial physics interval; completed samples kept");return;
        }
        m_alignment->time=m_alignment->originFrame+alignmentPhase(m_alignment->sample);m_frame=m_alignment->originFrame;
        if(dead(layer)||m_evidence.collision){stop("Alignment origin prefix died before the phase checkpoint; completed samples kept");return;}
        m_action=Action::AlignmentAnchored;return;
    }
    auto actual=frame();
    double nextTime=m_alignment?physicsTime()+schedulerStepFrames():double(actual);
    if(m_cbfEnabled&&!m_evidence.completion&&(!m_cbfBoundaryInputs.empty()||(!m_cbfPending.empty()&&m_cbfPending.front().time<nextTime))){rejectTrialIntegrity("CBF did not consume a queued command before its physics frame ended");return;}
    if(!m_alignment&&(actual<m_frame||actual>m_frame+1)){stop(fmt::format("Physics clock mismatch: expected f{}..{}, got f{}. No result for current input.",m_frame,m_frame+1,actual));return;}
    if(nextTime>physicsTime()&&m_scheduleCursor<m_schedule.size()&&m_schedule[m_scheduleCursor].time<nextTime-1e-8&&
        (replaying||m_phase==Phase::Advance||m_schedule[m_scheduleCursor].time<m_horizon)){
        stop("The native command phase did not run before physics advanced; input was not replayed late");return;
    }
    if(m_alignment){m_alignment->time=nextTime;m_frame=static_cast<Frame>(std::floor(nextTime));}else m_frame=actual;
    auditPairPath();
    if(pending())return;
    sampleReferencePath();
    if(pending())return;
    double until=replaying?macro.last:m_phase==Phase::Advance?macro.last:m_horizon;
    if(auto outcome=currentOutcome(until)){
        m_result=*outcome;m_action=Action::TrialDone;
    }
    if(debug)updateStatus();
}
Result<> Engine::load(fs::path const& p){
    if(clocked())return Err("Stop the current task first");
    if(selected.empty())return Err("Select a macro first");
    auto r=readProfile(p,macro);if(!r)return Err("{}",r.unwrapErr());profile=r.unwrap();m_profileExplicitlyLoaded=true;
    m_progressiveReplayMarkers=false;m_replayStatistics.reset(0);
    bool differentDistance=profile.pathDistance&&*profile.pathDistance!=DefaultPathDistance;
    publishEditorWindows();
    status="Loaded "+profile.config.key()+(profile.level!=levelHash()?"; other level revision (display only)":profile.solverVersion!=SolverVersion?"; historical solver (display only)":differentDistance?fmt::format("; saved recovery distance {}, current {}; display only",*profile.pathDistance,DefaultPathDistance):"; F6 skips completed results and measures missing inputs");refreshMarkers();updateStatus();return Ok();
}
Result<> Engine::unloadProfile(){
    if(clocked())return Err("Stop the current task before unloading a profile");
    profile={measurementConfig(),selected.empty()?std::string{}:macroHash(macro),{},levelHash()};
    m_profileExplicitlyLoaded=false;m_progressiveReplayMarkers=false;
    clearReplayStatistics();refreshMarkers();
    status="Profile unloaded";updateStatus();return Ok();
}
Result<> Engine::saveDisplay(std::map<std::size_t,std::string> const& changes,std::map<std::size_t,std::string> const& textChanges){
    if(clocked())return Err("Stop the current task before editing labels");
    if(changes.empty()&&textChanges.empty())return Ok();
    if(selected.empty()||profile.hash.empty())return Err("Select a macro and load its results first");
    for(auto const& [i,text]:changes)if(i>=profile.results.size()||!validDisplay(text))return Err("Use a non-negative number, or windows such as >3+2.50*+1 (maximum 80 characters)");
    for(auto const& [i,text]:textChanges)if(i>=profile.results.size())return Err("No frame window at this input");
    auto updated=profile;
    for(auto const& [i,text]:changes)updated.results[i].display=text;
    for(auto const& [i,text]:textChanges)updated.results[i].customLabel=text;
    auto r=writeProfile(updated,macro);if(!r)return r;
    profile=std::move(updated);publishEditorWindows(true);refreshMarkers();return Ok();
}
void Engine::updateStatus(){
    if(skipRendering()){m_visualsDirty=true;return;}
    if(!currentLayer())return;
    auto label=m_statusLabel.lock();
    if(replaying||(!running&&!recording&&m_replayStatisticsFinished)){
        if(label)label->setVisible(false);
        return;
    }
    if(!label||label->getParent()!=layer){
        auto* node=CCLabelBMFont::create("","chatFont.fnt");node->setAnchorPoint({0,.5f});node->setScale(.5f);node->setPosition({8,CCDirector::sharedDirector()->getWinSize().height-16});layer->addChild(node,10000);m_statusLabel=WeakRef<CCLabelBMFont>(node);label=m_statusLabel.lock();
    }
    auto message=status;
    label->setVisible(true);
    if(running&&debug)message=fmt::format("DEBUG {:.2f}x | f{:.2f} | sent:{} death:{} | {}",debugSpeed(),physicsTime(),m_evidence.targetDispatched,m_evidence.collision,status);
    label->setString(message.c_str());label->limitLabelWidth(CCDirector::sharedDirector()->getWinSize().width-16,.5f,.22f);
}
void Engine::refreshMarkers(){
    if(skipRendering()){m_visualsDirty=true;return;}
    m_visualsDirty=false;
    refreshStatistics();
    auto* live=currentLayer();
    if(!live||!live->m_objectLayer)return;
    auto* world=live->m_objectLayer;
    auto old=m_markers.lock();std::exchange(m_markers,{});m_markerRows.clear();
    if(old&&old->getParent())old->removeFromParentAndCleanup(true);
    auto* markers=WindowMarkerLayer::create();world->addChild(markers,10000);m_markers=markers;markers->setVisible(layer->m_isPracticeMode);
    bool always=Mod::get()->getSettingValue<bool>("always-show-windows");
    for(auto const& marker:windowMarkers(profile,macro,showWideWindows())){
        auto* row=markers->addMarker(marker,false);row->setVisible(!m_progressiveReplayMarkers||always||m_replayStatistics.reached(marker.index));
        m_markerRows.emplace(marker.index,WeakRef<CCNode>(row));
    }
}
void Engine::publishEditorWindows(bool onlyCurrent){
    EditorWindows::get().remember(m_sceneOverlayKey,m_optimize?m_optimize->committed:macro,profile,onlyCurrent);
}
void Engine::updateStatisticsVisibility(){
    bool visible=currentLayer()&&layer->m_isPracticeMode&&(replaying?m_replayHasWindows:m_replayStatisticsFinished.has_value())&&!m_resumeRecording;
    if(auto node=m_statistics.lock())node->setVisible(visible);
    else if(visible)refreshStatistics();
}
void Engine::clearReplayStatistics(){
    m_replayHasWindows=false;
    m_replayStatisticsFinished.reset();
    m_replayFeedback.clear();advanceReplayFeedback(0);
    m_replayStatistics.reset(m_progressiveReplayMarkers?macro.inputs.size():0);
    updateStatisticsVisibility();
}
void Engine::refreshStatistics(){
    if(!currentLayer())return;
    auto node=m_statistics.lock();
    if(!node||node->getParent()!=layer){
        auto* created=CCNode::create();created->setID("fw-statistics"_spr);layer->addChild(created,10001);
        m_statistics=WeakRef<CCNode>(created);node=m_statistics.lock();
    }
    node->removeAllChildrenWithCleanup(true);
    bool retained=!replaying&&m_replayStatisticsFinished.has_value();
    auto const& counts=retained?m_replayStatisticsFinished->counts:m_replayStatistics.counts;
    auto const& config=retained?m_replayStatisticsFinished->config:profile.config;
    auto win=CCDirector::sharedDirector()->getWinSize();
    float fontScale=.32f*float(Mod::get()->getSettingValue<double>("marker-label-size"));
    auto* probe=CCLabelBMFont::create("0","bigFont.fnt");
    float textHeight=probe->getContentSize().height*fontScale;
    float spacing=textHeight+2.f;
    auto textWidth=[&](std::string const& text){probe->setString(text.c_str());return probe->getContentSize().width*fontScale;};
    std::vector<std::pair<int,std::string>> groups;
    for(int bucket=9;bucket>=((config.cbf||config.accurate)?0:1);--bucket){auto label=histogramLabel(bucket,config.radius);if(!label.empty())groups.push_back({bucket,label});}
    int rows=groups.size();
    float nameWidth=0;
    for(auto const& group:groups)nameWidth=std::max(nameWidth,textWidth(group.second+":"));
    auto maximum=*std::max_element(counts.begin(),counts.end());
    maximum=std::max(maximum,profile.results.size());
    float numberWidth=textWidth(std::string(std::to_string(maximum).size(),'8'));
    constexpr float columnGap=4.f;
    float rowWidth=nameWidth+columnGap+numberWidth;
    float feedbackY=-(std::max(0,rows-1)+1.5f)*spacing;
    float totalHeight=-feedbackY+spacing+textHeight;
    float totalWidth=std::max({rowWidth,textWidth(formatDecimal(config.radius,2)+" frames"),textWidth(replayMillisecondsLabel(config.radius))});
    // Statistics rows are laid out downward from this local origin.
    node->setAnchorPoint({0,0});
    node->setPosition({8,win.height-38});
    node->setContentSize({totalWidth,totalHeight});
    node->setScale(std::min({1.f,std::max(40.f,win.height-46)/totalHeight,std::max(50.f,win.width-16)/std::max(1.f,totalWidth)}));
    int row=0;
    for(auto const& [bucket,label]:groups){
        auto* line=CCNode::create();line->setPosition({0,-row*spacing});node->addChild(line,0,100+bucket);
        auto* flash=CCLayerColor::create({255,255,255,0},rowWidth+6,spacing);flash->setAnchorPoint({0,0});flash->setPosition({-3,-spacing});line->addChild(flash,-1,3);
        auto rgb=histogramColor(bucket);ccColor3B color{rgb[0],rgb[1],rgb[2]};
        auto* name=OutlinedLabel::create(label+":");
        name->setAnchorPoint({1,1});name->setScale(fontScale);name->setPosition({nameWidth,0});name->setColor(color);line->addChild(name,0,1);
        auto* number=OutlinedLabel::create(std::to_string(counts[bucket]));
        number->setAnchorPoint({0,1});number->setScale(fontScale);number->setColor(color);number->setPosition({nameWidth+columnGap,0});line->addChild(number,0,2);++row;
    }
    auto* frames=OutlinedLabel::create("");frames->setAnchorPoint({0,1});frames->setScale(fontScale);frames->setPosition({0,feedbackY});node->addChild(frames,1);
    auto* milliseconds=OutlinedLabel::create("");milliseconds->setAnchorPoint({0,1});milliseconds->setScale(fontScale);milliseconds->setPosition({0,feedbackY-spacing});node->addChild(milliseconds,1);
    m_replayFrameLabel=WeakRef<CCNodeRGBA>(frames);m_replayMsLabel=WeakRef<CCNodeRGBA>(milliseconds);
    refreshReplayFeedback();
    updateStatisticsVisibility();
}
void Engine::refreshReplayFeedback(){
    auto frames=m_replayFrameLabel.lock(),milliseconds=m_replayMsLabel.lock();
    if(!frames||!milliseconds)return;
    if(auto value=m_replayFeedback.framePulse.frames){
        auto rgb=windowStyle(*value).color;
        static_cast<OutlinedLabel*>(frames.data())->setString(formatDecimal(*value,profile.config.wholeFrames()?0:int(Mod::get()->getSettingValue<int64_t>("marker-decimals")))+" frames");
        frames->setColor({rgb[0],rgb[1],rgb[2]});
    }
    if(auto value=m_replayFeedback.msPulse.frames)static_cast<OutlinedLabel*>(milliseconds.data())->setString(replayMillisecondsLabel(*value));
    milliseconds->setColor({255,255,255});
    if(auto node=m_statistics.lock()){
        auto win=CCDirector::sharedDirector()->getWinSize();auto size=node->getContentSize();
        float width=std::max({size.width,frames->getContentSize().width*frames->getScaleX(),milliseconds->getContentSize().width*milliseconds->getScaleX()});
        node->setScale(std::min({1.f,std::max(40.f,win.height-46)/std::max(1.f,size.height),std::max(50.f,win.width-16)/std::max(1.f,width)}));
    }
    advanceReplayFeedback(0);
}
void Engine::advanceReplayFeedback(double seconds){
    if(currentLayer()&&!layer->m_isPaused)m_replayFeedback.advance(seconds);
    auto opacity=static_cast<GLubyte>(std::round(m_replayFeedback.framePulse.opacity()*255));
    if(auto label=m_replayFrameLabel.lock()){label->setOpacity(opacity);label->setVisible(opacity>0);}
    if(auto label=m_replayMsLabel.lock()){
        label->setOpacity(static_cast<GLubyte>(std::round(m_replayFeedback.msPulse.opacity()*255)));
        label->setVisible(m_replayFeedback.msPulse.showsMilliseconds(Mod::get()->getSettingValue<double>("replay-ms-threshold")));
    }
}
void Engine::visitReplayWindow(std::size_t index){
    auto bucket=m_replayStatistics.visit(index,profile.results,profile.config.radius);
    if(auto found=m_markerRows.find(index);found!=m_markerRows.end())if(auto row=found->second.lock())row->setVisible(true);
    if(!bucket)return;
    if(auto width=feedbackWidth(profile.results[index]))m_replayFeedback.show(*width,Mod::get()->getSettingValue<double>("replay-ms-threshold"));
    auto node=m_statistics.lock();if(!node){refreshStatistics();node=m_statistics.lock();}
    if(!node)return;
    refreshReplayFeedback();
    auto* row=node->getChildByTag(100+int(*bucket));if(!row)return;
    if(auto* label=static_cast<OutlinedLabel*>(row->getChildByTag(2))){
        label->setString(std::to_string(m_replayStatistics.counts[*bucket]));
    }
    if(auto* flash=typeinfo_cast<CCLayerColor*>(row->getChildByTag(3))){
        flash->stopAllActions();flash->setOpacity(0);
        flash->runAction(CCSequence::create(CCFadeTo::create(.04f,85),CCFadeTo::create(.30f,0),nullptr));
    }
}
} // namespace fwc
