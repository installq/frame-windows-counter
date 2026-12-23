#pragma once
#include <cmath>

namespace fwc {
// Value-only state. Each restoration constructs new actions: neither a live
// action nor its mutable inner action is shared by checkpoint copies/trials.
struct DashActionInterval {
    float duration=0,elapsed=0,speed=1;
    bool firstTick=true;
    int tag=-1;
    template<class Action> void capture(Action* action){
        duration=action->getDuration();elapsed=action->m_elapsed;
        speed=action->getSpeedMod();firstTick=action->m_bFirstTick;tag=action->getTag();
    }
    template<class Action> void restore(Action* action) const{
        action->setDuration(duration);action->m_elapsed=elapsed;
        action->setSpeedMod(speed);action->m_bFirstTick=firstTick;action->setTag(tag);
    }
};
struct DashRotation {
    DashActionInterval repeat,rotation;
    float angleX=0,angleY=0,startX=0,startY=0;
    template<class Repeat,class Rotate> void capture(Repeat* outer,Rotate* inner){
        repeat.capture(outer);rotation.capture(inner);
        angleX=inner->m_fAngleX;angleY=inner->m_fAngleY;
        startX=inner->m_fStartAngleX;startY=inner->m_fStartAngleY;
    }
    bool valid() const{
        return std::isfinite(rotation.duration)&&rotation.duration>0&&
            std::isfinite(rotation.elapsed)&&rotation.elapsed>=0&&
            std::isfinite(rotation.speed)&&std::isfinite(repeat.speed)&&
            std::isfinite(angleX)&&std::isfinite(angleY)&&std::isfinite(startX)&&std::isfinite(startY);
    }
    // Must run AFTER runAction/startWithTarget, which resets elapsed/firstTick
    // and overwrites the rotation's starting angles from the current sprite.
    template<class Repeat,class Rotate> void restore(Repeat* outer,Rotate* inner) const{
        repeat.restore(outer);rotation.restore(inner);
        inner->m_fAngleX=angleX;inner->m_fAngleY=angleY;
        inner->m_fStartAngleX=startX;inner->m_fStartAngleY=startY;
    }
};
inline constexpr char CheckpointRotationPolicy[] = "player pose and values; dash icon/glow pose and independent tag12 rotation phase; no action ticks during CBF priming";
}
