#include "GeodeFiles.hpp"
#include "Panel.hpp"
#include "EditorWindows.hpp"
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/string.hpp>
#include <algorithm>
#include <charconv>
using namespace geode::prelude;
namespace fwc {
namespace {
constexpr std::size_t PerPage=24;
void sizeButton(CCMenuItemSpriteExtra* button,float width,float height){
    auto size=button->getContentSize();
    float scale=std::min({1.f,width/std::max(1.f,size.width),height/std::max(1.f,size.height)});
    button->setScale(scale);button->m_baseScale=scale;button->m_scaleMultiplier=1.07f;
}
CCMenuItemSpriteExtra* button(char const* text,CCObject* target,SEL_MenuHandler callback,float x,float y,CCMenu* menu,int width=85,char const* background="GJ_button_01.png"){
    auto* b=CCMenuItemSpriteExtra::create(ButtonSprite::create(text,width,true,"bigFont.fnt",background,18,.30f),target,callback);
    sizeButton(b,float(width),17);
    b->setPosition({x,y});menu->addChild(b);return b;
}
void buttonLabel(CCMenuItemSpriteExtra* button,std::string const& label,float width){
    static_cast<ButtonSprite*>(button->getNormalImage())->setString(label.c_str());
    sizeButton(button,width,17);
}
enum class Icon {Select,Rename,Duplicate,Export,Delete,New,Resume,Replay,Run,Debug,Stop};
CCNode* drawIcon(Icon icon){
    using enum Icon;
    auto* node=CCNode::create();
    node->setContentSize({22,22});node->setAnchorPoint({.5f,.5f});
    auto* draw=CCDrawNode::create();draw->setPosition({11,11});node->addChild(draw);
    constexpr ccColor4F ink{1,1,1,1};
    auto stroke=[&](std::initializer_list<CCPoint> points){
        for(auto next=points.begin()+1;next!=points.end();++next)draw->drawSegment(*(next-1),*next,1.05f,ink);
    };
    auto fill=[&](std::initializer_list<CCPoint> points){
        std::vector<CCPoint> vertices(points);
        draw->drawPolygon(vertices.data(),vertices.size(),ink,0,ink);
    };
    switch(icon){
        case Select:stroke({{-7,0},{-2,-5},{7,5}});break;
        case Rename:fill({{-7,-7},{-6,-2},{4,8},{8,4},{-2,-6}});break;
        case Duplicate:
            stroke({{-8,-3},{-8,8},{3,8}});stroke({{-4,-7},{-4,4},{7,4},{7,-7},{-4,-7}});break;
        case Export:
            stroke({{-7,-2},{-7,-7},{7,-7},{7,-2}});stroke({{0,-3},{0,8}});stroke({{-4,4},{0,8},{4,4}});break;
        case Delete:
            stroke({{-7,5},{7,5}});stroke({{-3,7},{3,7}});stroke({{-5,3},{-4,-7},{4,-7},{5,3}});break;
        case New:stroke({{-7,0},{7,0}});stroke({{0,-7},{0,7}});break;
        case Resume:fill({{-6,-6},{-6,6},{1,0}});stroke({{5,-6},{5,6}});break;
        case Replay:
            stroke({{-5,4},{-2,7},{4,7},{7,4},{7,-3},{3,-7},{-3,-7},{-7,-3}});
            fill({{-8,1},{-8,8},{-1,1}});break;
        case Run:fill({{-5,-7},{-5,7},{7,0}});break;
        case Debug:
            stroke({{-7,-2},{-7,1},{-4,6},{1,8},{6,5},{8,1},{8,-2},{-7,-2}});
            stroke({{0,0},{4,4}});break;
        case Stop:fill({{-6,-6},{-6,6},{6,6},{6,-6}});break;
    }
    return node;
}
CCMenuItemSpriteExtra* iconButton(Icon icon,CircleBaseColor color,CCObject* target,SEL_MenuHandler callback,float x,float y,CCMenu* menu,float size){
    auto* sprite=CircleButtonSprite::create(drawIcon(icon),color,CircleBaseSize::Small);
    auto* item=CCMenuItemSpriteExtra::create(sprite,target,callback);
    sizeButton(item,size,size);
    item->setPosition({x,y});menu->addChild(item);
    return item;
}
void alert(Result<> const& r){if(!r)FLAlertLayer::create("Frame Window Counter",r.unwrapErr(),"OK")->show();}
CCLabelBMFont* text(std::string const& s,float x,float y,float width,CCNode* parent){
    auto* l=CCLabelBMFont::create(s.c_str(),"chatFont.fnt");l->setAnchorPoint({0,.5f});l->setPosition({x,y});l->limitLabelWidth(width,.43f,.04f);parent->addChild(l,1);return l;
}
std::optional<std::size_t> wholeNumber(std::string_view text){
    if(text.empty())return {};
    std::size_t number=0;
    auto [end,code]=std::from_chars(text.data(),text.data()+text.size(),number);
    return code==std::errc{}&&end==text.data()+text.size()?std::optional(number):std::nullopt;
}
class NumberPopup : public Popup {
    TextInput* m_input=nullptr;
    std::size_t m_min=0,m_max=0;
    std::function<void(std::size_t)> m_apply;
    void cancel(CCObject*){onClose(nullptr);}
    void apply(CCObject*){
        auto value=wholeNumber(std::string(m_input->getString()));
        if(!value||*value<m_min||*value>m_max){
            FLAlertLayer::create("Invalid value",fmt::format("Enter a whole number from {} to {}.",m_min,m_max),"OK")->show();
            return;
        }
        auto callback=std::move(m_apply);
        onClose(nullptr);callback(*value);
    }
public:
    static void open(char const* title,std::size_t current,std::size_t first,std::size_t last,std::function<void(std::size_t)> apply){
        auto* popup=new NumberPopup;
        if(!popup->Popup::init(228,136)){delete popup;return;}
        popup->autorelease();popup->setTitle(title);
        popup->m_min=first;popup->m_max=last;popup->m_apply=std::move(apply);
        auto win=CCDirector::sharedDirector()->getWinSize();
        popup->m_mainLayer->setScale(std::min({1.f,(win.width-20.f)/228.f,(win.height-20.f)/136.f}));
        auto hint=fmt::format("{} to {}",first,last);
        auto* field=TextInput::create(135,hint);
        field->setCommonFilter(CommonFilter::Uint);field->setMaxCharCount(15);
        field->setString(std::to_string(current));field->setPosition({114,75});
        popup->m_input=field;popup->m_mainLayer->addChild(field);
        button("Cancel",popup,menu_selector(NumberPopup::cancel),65,30,popup->m_buttonMenu,70);
        button("Apply",popup,menu_selector(NumberPopup::apply),163,30,popup->m_buttonMenu,70);
        popup->show();field->focus();
    }
};
class MacroRenamePopup : public Popup {
    fs::path m_path;
    std::uint64_t m_session=0;
    TextInput* m_input=nullptr;
    std::function<void()> m_saved;
    bool init(fs::path const& path,std::string const& name,std::function<void()> saved){
        if(!Popup::init(300,140))return false;
        m_path=path;m_session=Engine::get().sessionGeneration();m_saved=std::move(saved);setTitle("Rename macro");
        auto win=CCDirector::sharedDirector()->getWinSize();m_mainLayer->setScale(std::min({1.f,(win.width-20)/300.f,(win.height-20)/140.f}));
        m_input=TextInput::create(250,"Macro name");m_input->setCommonFilter(CommonFilter::Any);m_input->setMaxCharCount(80);
        m_input->setString(name);m_input->setPosition({150,78});m_mainLayer->addChild(m_input);
        button("Cancel",this,menu_selector(MacroRenamePopup::onCancel),95,30,m_buttonMenu,80);
        button("Save",this,menu_selector(MacroRenamePopup::onSave),205,30,m_buttonMenu,80);return true;
    }
    void onCancel(CCObject*){onClose(nullptr);}
    void onSave(CCObject*){
        auto& engine=Engine::get();
        if(m_session!=engine.sessionGeneration()){FLAlertLayer::create("Rename macro","The level changed; open FW again.","OK")->show();return;}
        auto result=engine.renameMacro(m_path,m_input->getString());if(!result){alert(result);return;}
        auto saved=std::move(m_saved);onClose(nullptr);if(saved)saved();
    }
public:
    static MacroRenamePopup* create(fs::path const& path,std::string const& name,std::function<void()> saved){
        auto* popup=new MacroRenamePopup();if(popup->init(path,name,std::move(saved))){popup->autorelease();return popup;}delete popup;return nullptr;
    }
};
}
bool Panel::init(PauseLayer* pause){
    Engine::get().loadSessionData();
    if(!Popup::init(400,280))return false;
    m_pause=WeakRef<PauseLayer>(pause);m_session=Engine::get().sessionGeneration();setTitle("Frame Window Counter - installb","goldFont.fnt",.48f,15.f);
    auto win=CCDirector::sharedDirector()->getWinSize();
    m_mainLayer->setScale(std::min({1.f,(win.width-20.f)/400.f,(win.height-20.f)/280.f}));
    m_closeBtn->setScale(.65f);
    static constexpr std::array labels{"Fast","CBF Fast","Accurate*","Optimize*","Alignment"};
    for(int i=0;i<5;++i){auto* b=button(labels[i],this,menu_selector(Panel::onMode),48+i*76.f,239,m_buttonMenu,67,"GJ_button_02.png");b->setTag(i);m_modeButtons[i]=b;}
    button("Macros",this,menu_selector(Panel::onMacros),48,209,m_buttonMenu,64);
    button("Windows",this,menu_selector(Panel::onWindows),124,209,m_buttonMenu,64);
    button("Profiles",this,menu_selector(Panel::onProfiles),200,209,m_buttonMenu,64);
    m_importAction=button("Import",this,menu_selector(Panel::onImport),276,209,m_buttonMenu,64);
    m_showWideAction=button("Show >F",this,menu_selector(Panel::onToggleWide),276,209,m_buttonMenu,64);
    m_hideWideAction=button("Hide >F",this,menu_selector(Panel::onToggleWide),276,209,m_buttonMenu,64);
    m_unloadAction=button("Unload",this,menu_selector(Panel::onUnload),276,209,m_buttonMenu,64);
    m_modeHint=text("",18,224,364,m_mainLayer);
    button("Folder",this,menu_selector(Panel::onFolder),352,209,m_buttonMenu,64);
    m_summary=text("",18,191,364,m_mainLayer);
    m_config=text("",18,177,364,m_mainLayer);
    m_search=TextInput::create(162,"Search macros","chatFont.fnt");
    m_search->setFilter(std::string(getCommonFilterAllowedChars(CommonFilter::Any))+" ");
    m_search->setMaxCharCount(80);m_search->setAlignment(Label::Alignment::Left);
    m_search->setPosition({332,190});m_search->setScale(.62f);
    m_search->setID("search-macros"_spr);m_mainLayer->addChild(m_search,2);
    m_search->setCallback([this](std::string const& value){
        if(m_tab!=Tab::Macros)return;
        m_query=utils::string::toLower(value);m_page=0;refresh();
    });
    m_scroll=ScrollLayer::create({364,104});
    // The panel coordinates below specify the lower left of the viewport.
    // GD 2.2091 centers the scroll layer by default, shifting it by half
    // its size and overlapping the fixed footer.
    m_scroll->setAnchorPoint({0,0});
    m_scroll->setPosition({18,67});
    m_mainLayer->addChild(m_scroll);

    text("F =",18,51,24,m_mainLayer);
    button("<",this,menu_selector(Panel::onLess),52,51,m_buttonMenu,19);
    m_radiusButton=button("10",this,menu_selector(Panel::onEditRadius),81,51,m_buttonMenu,29);
    m_radiusButton->setID("edit-f"_spr);
    button(">",this,menu_selector(Panel::onMore),110,51,m_buttonMenu,19);
    m_previousPage=button("<",this,menu_selector(Panel::onPrev),155,51,m_buttonMenu,22);
    m_pageButton=button("1 / 1",this,menu_selector(Panel::onEditPage),200,51,m_buttonMenu,57);
    m_pageButton->setID("edit-page"_spr);
    m_nextPage=button(">",this,menu_selector(Panel::onNext),245,51,m_buttonMenu,22);
    m_saveAction=button("Save all",this,menu_selector(Panel::onSave),350,51,m_buttonMenu,62);
    struct ActionButton {Icon icon;CircleBaseColor color;char const* label;SEL_MenuHandler action;};
    ActionButton actions[]={
        {Icon::New,CircleBaseColor::Green,"New",menu_selector(Panel::onNew)},
        {Icon::Resume,CircleBaseColor::Green,"Resume",menu_selector(Panel::onResumeRecording)},
        {Icon::Replay,CircleBaseColor::Blue,"Replay",menu_selector(Panel::onReplay)},
        {Icon::Run,CircleBaseColor::Blue,"Run",menu_selector(Panel::onRun)},
        {Icon::Debug,CircleBaseColor::DarkPurple,"Debug Start",menu_selector(Panel::onDebugStart)},
        {Icon::Stop,CircleBaseColor::Red,"Stop",menu_selector(Panel::onStop)}
    };
    for(std::size_t i=0;i<std::size(actions);++i){
        auto const& action=actions[i];float x=43.f+62.8f*float(i);
        iconButton(action.icon,action.color,this,action.action,x,28,m_buttonMenu,25);
        auto* caption=text(action.label,x,10,55,m_mainLayer);caption->setAnchorPoint({.5f,.5f});caption->setScale(.34f);
    }
    refresh();return true;
}
Panel::MacroRow const& Panel::macroRow(fs::path const& path){
    auto [item,inserted]=m_macroRows.try_emplace(path);
    if(inserted){
        auto loaded=readMacro(path);
        if(!loaded)item->second={fwc::pathText(path.stem()),"Invalid native macro"};
        else{
            auto const& macro=loaded.unwrap();
            item->second={macro.name,fmt::format("{}{} [{} inputs] | {}",macroSourceActive(macro)?"":"[CBF inactive] ",
                macro.name,macro.inputs.size(),macro.finished?"Finished":"Unfinished")};
        }
    }
    return item->second;
}
void Panel::refreshMacroFiles(){
    m_files=macroFiles();
    if(!m_query.empty())
        std::erase_if(m_files,[this](auto const& path){return !utils::string::toLower(macroRow(path).name).contains(m_query);});
}
std::optional<fs::path> Panel::pickedMacro(CCObject* sender) const{
    auto* item=typeinfo_cast<CCNode*>(sender);
    if(m_tab!=Tab::Macros||!item||item->getTag()<0||std::size_t(item->getTag())>=m_files.size())return {};
    return m_files[item->getTag()];
}
void Panel::rememberNext(){
    auto& e=Engine::get();m_highlight=std::size_t(-1);
    for(std::size_t i=0;i<e.profile.results.size()&&i<e.macro.inputs.size();++i)if(displayableWindow(e.profile.results[i],e.profile.config.radius,showWideWindows())&&e.macro.inputs[i].frame>=e.frame()){m_highlight=i;break;}
    m_rows.clear();for(auto const& r:e.profile.results)if(displayableWindow(r,e.profile.config.radius,showWideWindows()))m_rows.push_back(r.index);
    auto found=std::find(m_rows.begin(),m_rows.end(),m_highlight);
    m_page=found==m_rows.end()?0:std::size_t(found-m_rows.begin())/PerPage;
}
void Panel::refresh(bool center,bool preserveScroll){
    auto& e=Engine::get();
    bool macros=m_tab==Tab::Macros,windows=m_tab==Tab::Windows;
    if(m_search->isVisible()!=macros){
        if(!macros)m_search->unfocus();
        m_search->setVisible(macros);
        m_search->setEnabled(macros);
    }
    m_saveAction->setVisible(windows);
    m_importAction->setVisible(macros);
    m_showWideAction->setVisible(windows&&!showWideWindows());
    m_hideWideAction->setVisible(windows&&showWideWindows());
    m_unloadAction->setVisible(m_tab==Tab::Profiles);
    m_summary->setString(e.macro.name.empty()?"No macro selected":((e.recording?"REC: ":"Macro: ")+e.macro.name).c_str());
    m_summary->limitLabelWidth(macros?254.f:364.f,.43f,.04f);
    auto mode=measurementMode();
    static constexpr std::array modes{"fast","cbf fast","accurate","optimize","alignment"};
    for(std::size_t i=0;i<m_modeButtons.size();++i){
        static_cast<ButtonSprite*>(m_modeButtons[i]->getNormalImage())->setOpacity(mode==modes[i]?255:185);
        m_modeButtons[i]->setEnabled(!e.clocked());
    }
    auto cfg=measurementConfig();
    auto hint=mode=="fast"?"Multi-window at 240 Hz  |  * Experimental modes":
        mode=="cbf fast"?"Single-window assumption (SWA) with CBF  |  * Experimental modes":
        mode=="accurate"?"Experimental  |  SWA  |  tests input pairs":
        mode=="optimize"?"Experimental  |  SWA  |  adjusts input timing in the selected macro":
        "SWA with CBF  |  compares 100 alignments";
    m_modeHint->setString(hint);m_modeHint->limitLabelWidth(364,.33f,.19f);
    auto done=std::count_if(e.profile.results.begin(),e.profile.results.end(),[](auto const& r){return r.complete;});
    auto activity=e.resumingRecording()?"returning to recording end":e.running?"measuring":e.recording?"recording":e.replaying?"replaying":"idle";
    auto profileLabel=done||!e.profile.results.empty()?e.profile.config.key():std::string("no profile");
    m_config->setString(fmt::format("{} | {} ({} saved)",activity,profileLabel,done).c_str());
    m_config->limitLabelWidth(364,.43f,.04f);
    buttonLabel(m_radiusButton,std::to_string(cfg.radius),29);
    m_radiusButton->setEnabled(!e.clocked());
    auto* content=m_scroll->m_contentLayer;float oldScroll=content->getPositionY();content->removeAllChildrenWithCleanup(true);
    if(macros)refreshMacroFiles();
    else if(m_tab==Tab::Profiles)m_files=e.selected.empty()?std::vector<fs::path>{}:profileFiles(macroHash(e.macro));
    else {m_rows.clear();for(auto const& r:e.profile.results)if(displayableWindow(r,e.profile.config.radius,showWideWindows()))m_rows.push_back(r.index);}
    auto count=windows?m_rows.size():m_files.size();
    m_pages=std::max<std::size_t>(1,(count+PerPage-1)/PerPage);
    m_page=std::min(m_page,m_pages-1);
    buttonLabel(m_pageButton,fmt::format("{} / {}",m_page+1,m_pages),57);
    m_previousPage->setEnabled(m_page>0);
    m_nextPage->setEnabled(m_page+1<m_pages);
    auto first=m_page*PerPage,last=std::min(count,first+PerPage);
    float height=std::max(104.f,float(last-first)*26.f);
    content->setContentSize({364,height});
    auto* menu=CCMenu::create();menu->ignoreAnchorPointForPosition(false);menu->setAnchorPoint({0,0});menu->setContentSize({364,height});menu->setPosition({0,0});content->addChild(menu,2);
    float target=height-13;
    for(std::size_t row=first;row<last;++row){
        float y=height-13-float(row-first)*26;
        auto* bg=CCScale9Sprite::create("square02_001.png");bg->setContentSize({360,24});bg->setPosition({182,y});bg->setOpacity(160);bg->setColor({35,55,78});content->addChild(bg);
        if(windows){
            auto i=m_rows[row];auto const& r=e.profile.results[i];auto const& event=e.macro.inputs[i];
            if(i==m_highlight){bg->setColor({80,125,45});bg->setOpacity(230);target=y;}
            text(fmt::format("#{} f{} {} P{} B{}",i+1,event.frame,event.down?"click":"release",event.player2?2:1,event.button),8,y,146,content);
            // Filters are character allowlists: an empty filter rejects all typing.
            auto* labelEditor=TextInput::create(129,"Text (optional)");labelEditor->setCommonFilter(CommonFilter::Any);labelEditor->setMaxCharCount(0);labelEditor->setScale(.60f);labelEditor->setPosition({287,y});
            auto labelDraft=m_textDrafts.find(i);labelEditor->setString(labelDraft==m_textDrafts.end()?r.customLabel:labelDraft->second);
            labelEditor->setCallback([this,i](std::string const& value){m_textDrafts[i]=value;});content->addChild(labelEditor,3);
            auto* editor=TextInput::create(140,r.ignored?">F (skipped)":"FW","chatFont.fnt");
            editor->setFilter("0123456789.+*> ");editor->setMaxCharCount(80);editor->setScale(.60f);editor->setPosition({200.f,y});
            auto it=m_drafts.find(i);
            editor->setString(it==m_drafts.end()?(r.ignored?r.display:format(r,!e.profile.config.wholeFrames(),false,2)):it->second);
            editor->setCallback([this,i](std::string const& value){m_drafts[i]=value;});content->addChild(editor,3);
        }else if(macros){
            auto const& path=m_files[row];
            if(path==e.selected)bg->setColor({65,110,50});
            text(macroRow(path).label,8,y,202,content);
            struct RowAction {Icon icon;CircleBaseColor color;char const* id;SEL_MenuHandler action;};
            RowAction actions[]={
                {Icon::Select,CircleBaseColor::Green,"select-macro"_spr,menu_selector(Panel::onPick)},
                {Icon::Rename,CircleBaseColor::Blue,"rename-macro"_spr,menu_selector(Panel::onRename)},
                {Icon::Duplicate,CircleBaseColor::Blue,"duplicate-macro"_spr,menu_selector(Panel::onDuplicate)},
                {Icon::Export,CircleBaseColor::DarkAqua,"export-macro"_spr,menu_selector(Panel::onExport)},
                {Icon::Delete,CircleBaseColor::Red,"delete-macro"_spr,menu_selector(Panel::onDelete)}
            };
            for(std::size_t i=0;i<std::size(actions);++i){
                auto const& action=actions[i];
                auto* item=iconButton(action.icon,action.color,this,action.action,226.f+29.f*float(i),y,menu,20);
                item->setID(action.id);item->setTag(static_cast<int>(row));
            }
        }else{
            std::string label;
            auto loaded=readProfile(m_files[row],e.macro);
            if(loaded){auto const& p=loaded.unwrap();label=fmt::format("{} | {} saved | s{}{}{}",p.config.key(),std::count_if(p.results.begin(),p.results.end(),[](auto const& r){return r.complete;}),p.solverVersion,p.pathDistance?fmt::format(" | d{:.4g}",*p.pathDistance):"",p.level!=e.levelHash()?" | other level":"");}
            else label="Cannot load: "+loaded.unwrapErr();
            text(label,8,y,278,content);
            auto* item=button("Load",this,menu_selector(Panel::onPick),327,y,menu,56);
            item->setTag(static_cast<int>(row));
        }
    }
    if(first==last){
        auto message=macros?(m_query.empty()?"Start a new macro or import an FWC, zBot or Mega Hack file.":"No macros match your search."):
            windows?"No visible results. Run a measurement or select Show >F.":"No saved profiles for this macro.";
        text(message,8,52,348,content);
    }
    m_scroll->scrollToTop();
    if(preserveScroll)content->setPositionY(std::clamp(oldScroll,104.f-height,0.f));
    if(center&&m_tab==Tab::Windows)content->setPositionY(std::clamp(52.f-target,104.f-height,0.f));
}
void Panel::resume(){auto pause=m_pause.lock();auto session=m_session;onClose(nullptr);if(pause&&session==Engine::get().sessionGeneration())pause->onResume(nullptr);}
void Panel::onMacros(CCObject*){m_tab=Tab::Macros;m_page=0;refresh();}
void Panel::onWindows(CCObject*){m_tab=Tab::Windows;rememberNext();refresh(true);}
void Panel::onProfiles(CCObject*){m_tab=Tab::Profiles;m_page=0;refresh();}
void Panel::onPick(CCObject* sender){
    auto* node=typeinfo_cast<CCNode*>(sender);
    if(m_tab==Tab::Windows||!node||node->getTag()<0||std::size_t(node->getTag())>=m_files.size())return;
    auto r=m_tab==Tab::Macros?Engine::get().select(m_files[node->getTag()]):Engine::get().load(m_files[node->getTag()]);
    alert(r);if(r)clearDrafts();refresh(false,true);
}
void Panel::onDelete(CCObject* sender){
    if(Engine::get().clocked()){FLAlertLayer::create("Delete macro","Stop the current task first (F7).","OK")->show();return;}
    auto path=pickedMacro(sender);if(!path)return;
    auto name=macroRow(*path).name;
    Ref<Panel> self(this);
    createQuickPopup("Delete macro?",fmt::format("Delete <cy>{}</c>?\nSaved frame-window files will be kept.",name),"Cancel","Delete",[self,path=*path](FLAlertLayer*,bool confirmed){
        if(!confirmed||self->m_session!=Engine::get().sessionGeneration())return;
        auto r=Engine::get().deleteMacro(path);alert(r);
        if(r){self->m_macroRows.erase(path);self->clearDrafts();}
        self->refresh(false,true);
    },true,true);
}
void Panel::onToggleWide(CCObject*){
    Mod::get()->setSavedValue("show-wide-windows",!showWideWindows());
    Engine::get().refreshMarkers();
    EditorWindows::get().refresh();
    rememberNext();refresh(true);
}
void Panel::onUnload(CCObject*){
    auto result=Engine::get().unloadProfile();
    alert(result);if(result)clearDrafts();
    refresh(false,true);
}
void Panel::onDuplicate(CCObject* sender){
    auto path=pickedMacro(sender);if(!path)return;
    auto copied=Engine::get().duplicateMacro(*path);
    if(!copied){FLAlertLayer::create("Duplicate macro",copied.unwrapErr(),"OK")->show();return;}
    alert(Engine::get().select(copied.unwrap()));clearDrafts();
    refreshMacroFiles();
    auto found=std::find(m_files.begin(),m_files.end(),copied.unwrap());
    if(found!=m_files.end())m_page=std::size_t(found-m_files.begin())/PerPage;
    refresh();
}
void Panel::onRename(CCObject* sender){
    if(Engine::get().clocked()){FLAlertLayer::create("Rename macro","Stop the current task first (F7).","OK")->show();return;}
    auto path=pickedMacro(sender);if(!path)return;
    auto loaded=readMacro(*path);if(!loaded){FLAlertLayer::create("Rename macro",loaded.unwrapErr(),"OK")->show();return;}
    Ref<Panel> self(this);
    if(auto* popup=MacroRenamePopup::create(*path,loaded.unwrap().name,[self,path=*path]{self->m_macroRows.erase(path);self->refresh(false,true);}))popup->show();
}
void Panel::onExport(CCObject* sender){
    auto source=pickedMacro(sender);if(!source)return;
    auto loaded=readMacro(*source);
    if(!loaded){FLAlertLayer::create("Export macro",loaded.unwrapErr(),"OK")->show();return;}
    auto macro=std::move(loaded.unwrap());
    auto name=macro.name;
    for(char& ch:name)if(std::string_view("<>:\"/\\|?*").contains(ch)||static_cast<unsigned char>(ch)<32)ch='_';
    auto end=name.find_last_not_of(" .");
    name=end==std::string::npos?"Macro":name.substr(0,end+1);
    auto filename=fs::path(utils::string::utf8ToWide(name+".fwmacro.json"));
    m_picker.spawn(file::pick(file::PickMode::SaveFile,file::FilePickOptions{
        .defaultPath=asp::fs::Path::fromStdPath(filename),.filters={{.description="Frame Window Counter macro",.files={"*.fwmacro.json"}}}
    }),[macro=std::move(macro)](file::PickResult result){
        if(!result){FLAlertLayer::create("Export macro",result.unwrapErr(),"OK")->show();return;}
        if(!result.unwrap())return;
        auto saved=writeMacro(result.unwrap()->toStdPath().unwrap(),macro);
        if(!saved){FLAlertLayer::create("Export macro",saved.unwrapErr(),"OK")->show();return;}
        Notification::create("Macro exported",NotificationIcon::Success)->show();
    });
}
void Panel::onImport(CCObject*){
    auto& engine=Engine::get();
    if(engine.clocked()){FLAlertLayer::create("Import macro","Stop the current task first.","OK")->show();return;}
    auto level=engine.levelHash();
    if(level.empty()){FLAlertLayer::create("Import macro","Open FW from the level where you want to use the macro.","OK")->show();return;}
    m_picker.spawn(file::pick(file::PickMode::OpenFile,file::FilePickOptions{
        .filters={{.description="FWC, zBot and Mega Hack macros",.files={"*.fwmacro.json","*.gdr","*.gdr.json","*.gdr2"}}}
    }),[this,level](file::PickResult result){
        if(!result){FLAlertLayer::create("Import",result.unwrapErr(),"OK")->show();return;}
        auto path=result.unwrap();if(!path)return;
        auto& engine=Engine::get();
        if(m_session!=engine.sessionGeneration()||engine.clocked())return;
        auto loaded=readMacroImport(path->toStdPath().unwrap(),level);
        if(!loaded){FLAlertLayer::create("Import",loaded.unwrapErr(),"OK")->show();return;}
        auto stamp=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        static unsigned serial=0;
        fs::path dest;std::error_code error;
        do{dest=macroDirectory()/fmt::format("import-{}-{}.fwmacro.json",stamp,++serial);}while(fs::exists(dest,error)&&!error);
        if(error){FLAlertLayer::create("Import",error.message(),"OK")->show();return;}
        auto saved=writeMacro(dest,loaded.unwrap());alert(saved);if(!saved)return;
        auto selected=engine.select(dest);alert(selected);if(selected)clearDrafts();
        m_tab=Tab::Macros;m_query.clear();m_search->setString("");refreshMacroFiles();
        auto found=std::find(m_files.begin(),m_files.end(),dest);
        m_page=found==m_files.end()?0:std::size_t(found-m_files.begin())/PerPage;
        refresh();
    });
}
void Panel::onNew(CCObject*){auto r=Engine::get().record(true);alert(r);if(r)resume();}
void Panel::onResumeRecording(CCObject*){
    auto& e=Engine::get();
    if(e.selected.empty()){alert(Err("Select an unfinished macro to resume, or use New."));return;}
    auto r=e.record();alert(r);if(r)resume();
}
void Panel::onRun(CCObject*){auto r=Engine::get().start();alert(r);if(r)resume();}
void Panel::onDebugStart(CCObject*){auto r=Engine::get().start(false,true);alert(r);if(r)resume();}
void Panel::onReplay(CCObject*){auto r=Engine::get().start(true);alert(r);if(r){Engine::get().debug=true;resume();}}
void Panel::onStop(CCObject*){Engine::get().stop();m_macroRows.clear();refresh(false,true);}
void Panel::onSave(CCObject*){
    if(m_tab!=Tab::Windows)return;
    auto r=Engine::get().saveDisplay(m_drafts,m_textDrafts);alert(r);if(r)clearDrafts();refresh(false,true);
}
void Panel::onMode(CCObject* sender){
    if(Engine::get().clocked())return;
    auto* node=typeinfo_cast<CCNode*>(sender);
    static constexpr std::array modes{"fast","cbf fast","accurate","optimize","alignment"};
    if(!node||std::size_t(node->getTag())>=modes.size())return;
    setMeasurementMode(modes[node->getTag()]);refresh(false,true);
}
void Panel::onLess(CCObject*){if(!Engine::get().clocked()){setMeasurementRadius(measurementRadius()-1);refresh(false,true);}}
void Panel::onMore(CCObject*){if(!Engine::get().clocked()){setMeasurementRadius(measurementRadius()+1);refresh(false,true);}}
void Panel::onEditRadius(CCObject*){
    if(Engine::get().clocked())return;
    Ref<Panel> self(this);
    NumberPopup::open("Set F",std::size_t(measurementRadius()),10,20,[self](std::size_t value){
        auto& engine=Engine::get();
        if(self->m_session!=engine.sessionGeneration()||engine.clocked())return;
        setMeasurementRadius(static_cast<int>(value));self->refresh(false,true);
    });
}
void Panel::onEditPage(CCObject*){
    Ref<Panel> self(this);
    NumberPopup::open("Go to page",m_page+1,1,m_pages,[self](std::size_t page){
        if(self->m_session!=Engine::get().sessionGeneration())return;
        self->m_page=page-1;self->refresh();
    });
}
void Panel::onPrev(CCObject*){if(m_page){--m_page;refresh();}}
void Panel::onNext(CCObject*){if(m_page+1<m_pages){++m_page;refresh();}}
void Panel::onFolder(CCObject*){file::openFolder(Mod::get()->getSaveDir());}
Panel* Panel::create(PauseLayer* p){auto* panel=new Panel;if(panel->init(p)){panel->autorelease();return panel;}delete panel;return nullptr;}
}
