#pragma once
#include "Core.hpp"
#include <matjson.hpp>
namespace fwc {
struct Profile {
    Config config;
    std::string hash;
    std::vector<Measurement> results;
    std::string level;
    std::vector<PairMeasurement> pairs;
    int accurateVersion=4;
    int solverVersion=SolverVersion;
    std::optional<double> pathDistance;
};
Profile decodeProfile(matjson::Value const&,Macro const&,std::string const& expectedHash,std::string const& currentLevel="");
matjson::Value encodeProfile(Profile const&,Macro const&,double defaultPathDistance=DefaultPathDistance);
std::string profileResumeIssue(Profile const&,std::string const& macroHash,Config const&,std::string const& level,double distance);
}
