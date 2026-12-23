#pragma once
#include "ProfileJSON.hpp"
#include "WindowOverlay.hpp"
#include <Geode/Geode.hpp>
#include <filesystem>

namespace fwc {
namespace fs = std::filesystem;
struct AccurateRun {
    std::string id,hash,level;
    int radius=10;
    Frame start=0;
    bool finished=false,seeding=true;
    std::vector<InputPair> planned;
    std::vector<PairMeasurement> pairs;
    Config seedConfig;
    std::vector<Measurement> seed;
    std::string stopReason;
    double pathDistance=DefaultPathDistance;
};
fs::path accurateDirectory();
geode::Result<> writeOptimizeTrace(std::string const& id,matjson::Value const&);
geode::Result<> writeAlignmentTrace(std::string const& id,matjson::Value const&);
geode::Result<> writeAccurateRun(AccurateRun const&,Macro const&);
fs::path macroDirectory();
fs::path profileDirectory();
std::vector<fs::path> macroFiles();
std::vector<fs::path> profileFiles(std::string const& hash);
geode::Result<Macro> readMacro(fs::path const&);
geode::Result<Macro> readMacroImport(fs::path const&,std::string const& level);
geode::Result<> writeMacro(fs::path const&, Macro const&);
std::string macroHash(Macro const&);
fs::path profilePath(std::string const&, Config const&,std::string const& level="",int accurateVersion=4,int solverVersion=SolverVersion,double pathDistance=DefaultPathDistance);
geode::Result<Profile> readProfile(fs::path const&, Macro const&,std::string const& currentLevel="");
geode::Result<std::optional<Profile>> findProfile(Macro const&,Config const&,std::string const& currentLevel,double pathDistance=DefaultPathDistance);
geode::Result<> writeProfile(Profile const&, Macro const&);
geode::Result<> writeWindowOverlay(WindowOverlay const&);
geode::Result<std::optional<WindowOverlay>> readWindowOverlay(std::string const& levelKey);
} // namespace fwc
