#pragma once
#include <cmath>
#include <cstddef>
#include <set>
#include <stdexcept>
#include <utility>

namespace fwc {
// Voluntary origin rebuilds are independent of automatic drift recovery.
class CbfCheckpointGate {
    bool m_enabled=false;
    std::set<std::pair<std::size_t,double>> m_refreshed;
public:
    void reset(bool enabled){m_enabled=enabled;m_refreshed.clear();}
    bool enabled() const{return m_enabled;}
    bool take(std::size_t input,double reference,bool swa,bool screened,bool ignored){
        if(!m_enabled||ignored||(swa&&!screened))return false;
        if(!std::isfinite(reference))throw std::invalid_argument("Invalid CBF checkpoint reference");
        return m_refreshed.emplace(input,reference).second;
    }
};
}
