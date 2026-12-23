#pragma once
#include "Core.hpp"
#include <string_view>

namespace fwc {
Macro decodeMacroImport(std::string_view bytes,std::string name,std::string level);
}
