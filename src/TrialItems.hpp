#pragma once
namespace fwc {
// Native practice restoration intentionally preserves marked item/timer
// values across deaths. A controlled measurement must rewind those too.
template<class Manager> struct TrialItems {
    decltype(Manager::m_itemCountMap) counts;
    decltype(Manager::m_persistentItemCountMap) persistentCounts;
    decltype(Manager::m_persistentTimerItemSet) persistentTimers;
    decltype(Manager::m_timerItemMap) timers;
    void capture(Manager const* manager){
        if(!manager)return;
        counts=manager->m_itemCountMap;persistentCounts=manager->m_persistentItemCountMap;
        persistentTimers=manager->m_persistentTimerItemSet;timers=manager->m_timerItemMap;
    }
    void restore(Manager* manager) const{
        if(!manager)return;
        manager->m_itemCountMap=counts;manager->m_persistentItemCountMap=persistentCounts;
        manager->m_persistentTimerItemSet=persistentTimers;manager->m_timerItemMap=timers;
    }
};
}
