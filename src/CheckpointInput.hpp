#pragma once
#include <optional>
namespace fwc {
// PlayLayer rewrites these bits from physical UI keys on every native load.
// Trials must use their saved input state, without corrupting the reusable CP.
template<class Reference,class Checkpoint> class CheckpointInputGuard {
    struct Saved {Reference checkpoint;bool jump;};
    std::optional<Saved> m_first,m_second;
public:
    CheckpointInputGuard(bool controlled,Checkpoint* first,Checkpoint* second){
        if(controlled&&first)m_first.emplace(Saved{Reference(first),first->m_jumpBuffered});
        if(controlled&&second)m_second.emplace(Saved{Reference(second),second->m_jumpBuffered});
    }
    CheckpointInputGuard(CheckpointInputGuard const&)=delete;
    CheckpointInputGuard& operator=(CheckpointInputGuard const&)=delete;
    ~CheckpointInputGuard(){
        if(m_first)m_first->checkpoint.data()->m_jumpBuffered=m_first->jump;
        if(m_second)m_second->checkpoint.data()->m_jumpBuffered=m_second->jump;
    }
};
template<class Checkpoint>
void primeCheckpointInput(Checkpoint* checkpoint,bool jumpBuffered,bool dashing,bool held){
    if(checkpoint)checkpoint->m_jumpBuffered=jumpBuffered||(dashing&&held);
}
}
