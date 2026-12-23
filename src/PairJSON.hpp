#pragma once
#include "Core.hpp"
#include <matjson.hpp>

namespace fwc {
matjson::Value eventRef(Macro const&,std::optional<std::size_t>);
matjson::Value encodePair(InputPair const&,Macro const&);
matjson::Value encodePairResult(PairMeasurement const&,Macro const&);
PairMeasurement decodePair(matjson::Value const&,Macro const&,int radius,std::vector<Bounds> const&,int algorithm=3);
}
