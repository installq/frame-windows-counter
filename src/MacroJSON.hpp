#pragma once
#include "Core.hpp"
#include <matjson.hpp>
namespace fwc {
matjson::Value encodePackedShifts(std::vector<FollowingShift> const&);
matjson::Value encodeMacro(Macro const&);
matjson::Value canonicalMacro(Macro const&);
Macro decodeMacro(matjson::Value const&);
}
