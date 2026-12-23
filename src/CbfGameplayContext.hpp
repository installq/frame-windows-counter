#pragma once
namespace fwc {
// CBF 1.5 refuses to build its queue while an editor reference exists, even
// when a separate, live PlayLayer is running. Hide only that reference during
// its delta/queue call, and restore it before returning to the caller.
template<class Manager> class CbfGameplayContext {
    Manager* m_manager;
    decltype(Manager::m_levelEditorLayer) m_editor;
public:
    CbfGameplayContext(Manager* manager,bool controlledGameplay):m_manager(controlledGameplay?manager:nullptr),m_editor(m_manager?m_manager->m_levelEditorLayer:nullptr){
        if(m_manager)m_manager->m_levelEditorLayer=nullptr;
    }
    CbfGameplayContext(CbfGameplayContext const&)=delete;
    CbfGameplayContext& operator=(CbfGameplayContext const&)=delete;
    ~CbfGameplayContext(){if(m_manager&&!m_manager->m_levelEditorLayer)m_manager->m_levelEditorLayer=m_editor;}
};
}
