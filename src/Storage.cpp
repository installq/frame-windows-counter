#include "GeodeFiles.hpp"
#include "Storage.hpp"
#include "PairJSON.hpp"
#include "MacroJSON.hpp"
#include "MacroImport.hpp"
#include "CompletionGate.hpp"
#include <Geode/utils/file.hpp>
#include <Geode/utils/hash.hpp>
#include <Geode/utils/string.hpp>
#include <fstream>
#include <cmath>
#include <set>
#include <stdexcept>

using namespace geode::prelude;
namespace fwc {
namespace {
template<class T> T field(matjson::Value const& j, char const* key) {
    auto r=j[key].as<T>();
    if(!r) throw std::runtime_error(std::string("Invalid or missing field: ")+key);
    return r.unwrap();
}
Result<> atomicWrite(fs::path const& path, matjson::Value const& j) {
    try {
        fs::create_directories(path.parent_path());
        auto tmp=path; tmp+=".tmp";
        std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
        if(!out) return Err("Cannot open temporary file for writing");
        out<<j.dump(); out.flush();
        if(!out) return Err("Could not write all data (disk full?)");
        out.close();
#ifdef GEODE_IS_WINDOWS
        if(!MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return Err("Atomic file replacement failed (Windows error {})",GetLastError());
#else
        fs::rename(tmp,path);
#endif
        return Ok();
    } catch(std::exception const& e) { return Err("Save failed: {}",e.what()); }
}
std::vector<fs::path> files(fs::path const& dir, std::string const& suffix) {
    std::vector<fs::path> out;
    std::error_code ec;
    if(!fs::exists(dir,ec)) return out;
    for(fs::directory_iterator i(dir,ec),end;i!=end&&!ec;i.increment(ec))
        if(i->is_regular_file(ec)&&i->path().filename().string().ends_with(suffix)) out.push_back(i->path());
    std::sort(out.begin(),out.end());
    return out;
}
} // namespace
fs::path macroDirectory(){return Mod::get()->getSaveDir().toStdPath().unwrap()/"macros";}
fs::path profileDirectory(){return Mod::get()->getSaveDir().toStdPath().unwrap()/"windows";}
fs::path accurateDirectory(){return Mod::get()->getSaveDir().toStdPath().unwrap()/"accurate";}
Result<> writeWindowOverlay(WindowOverlay const& overlay){
    return atomicWrite(Mod::get()->getSaveDir().toStdPath().unwrap()/"editor-windows"/(fwc::digest256(overlay.levelKey).toString()+".json"),encodeWindowOverlay(overlay));
}
Result<std::optional<WindowOverlay>> readWindowOverlay(std::string const& key){
    auto path=Mod::get()->getSaveDir().toStdPath().unwrap()/"editor-windows"/(fwc::digest256(key).toString()+".json");
    std::error_code error;bool exists=fs::exists(path,error);
    if(error)return Err("Cannot check editor overlay: {}",error.message());
    if(!exists)return Ok(std::optional<WindowOverlay>{});
    auto json=file::readJson(asp::fs::Path::fromStdPath(path));if(!json)return Err("Cannot read editor overlay: {}",json.unwrapErr());
    try{return Ok(std::optional<WindowOverlay>{decodeWindowOverlay(json.unwrap(),key)});}catch(std::exception const& e){return Err("Malformed editor overlay: {}",e.what());}
}
Result<> writeOptimizeTrace(std::string const& id,matjson::Value const& data){return atomicWrite(Mod::get()->getSaveDir().toStdPath().unwrap()/"optimize"/(id+".fwoptimize.json"),data);}
Result<> writeAlignmentTrace(std::string const& id,matjson::Value const& data){return atomicWrite(Mod::get()->getSaveDir().toStdPath().unwrap()/"alignment"/(id+".fwalignment.json"),data);}
Result<> writeAccurateRun(AccurateRun const& run,Macro const& macro){
    auto pairs=matjson::Value::array(),planned=matjson::Value::array();
    for(auto const& p:run.pairs)pairs.push(encodePairResult(p,macro));
    for(auto const& p:run.planned)planned.push(encodePair(p,macro));
    auto j=matjson::makeObject({{"format","installb.fwaccurate"},{"version",4},{"run-id",run.id},{"macro-sha256",run.hash},{"measured-level-sha256",run.level},{"mode","accurate"},{"cbf",false},{"F",run.radius},{"start-frame",run.start},{"finished",run.finished},{"phase",run.seeding?"fast-filter":"pairs"},
        {"filter","Skip >F inputs and x outside c1 fast survivors; c2 fast mask is diagnostic only"},
        {"y-search-policy","0,+1,-1,+2,-2,... within original c2 bounds; first survivor is anchor; scan later then earlier up to F from anchor, stopping at first death or bound; reuse observed probes"},
        {"offset-first",-run.radius},{"offset-last",run.radius},{"planned-pairs",planned},{"pairs",pairs},{"stop-reason",run.stopReason},{"baseline-policy","(0,0) must survive before rows, in rows and after rows"}});
    auto legal=matjson::Value::array();auto bounds=intervals(macro,run.radius);
    for(std::size_t i=0;i<bounds.size();++i)legal.push(matjson::makeObject({{"index",i},{"lo",bounds[i].lo},{"hi",bounds[i].hi},{"effective",bounds[i].effective}}));
    j["input-bounds"]=legal;
    j["horizon-policy"]="min(t_c3,t_c3+y); virtual tail unchanged; path reference at the actual cutoff";
    j["fast-config"]=run.seedConfig.key();
    auto domains=matjson::Value::array();
    for(std::size_t i=0;i<run.seed.size();++i){
        auto const& seed=run.seed[i];if(!seed.complete)continue;
        auto entry=eventRef(macro,i);entry["ignored"]=seed.ignored;entry["mask"]=accurateDomain(seed,bounds.at(i),run.radius);
        auto windows=matjson::Value::array();
        for(auto const& w:seed.windows)windows.push(matjson::makeObject({{"left",w.left},{"right",w.right},{"width",w.width},{"original",w.original}}));
        entry["windows"]=windows;domains.push(entry);
    }
    j["fast-domains"]=domains;
    j["swa"]=true;j["tps"]=240;j["default-width"]=2*run.radius+1;j["solver-version"]=SolverVersion;
    j["completion-policy"]=CompletionPolicy;
    j["endpoint-distance-policy"]=EndpointDistancePolicy;
    j["path-distance-limit"]=run.pathDistance;
    j["recording-end-frame-exclusive"]=macro.last;j["recording-completed"]=macro.finished;
    j["terminal-policy"]="If c3 is missing, survive through the recorded end or the intercepted native ending request; a virtual c2 has 2F+1 equivalent offsets";
    j["invalid-offset-policy"]="Outside c1 fast survivors: R_x=0. Bounds are +/-F and previous +1; releases use next -1, late clicks may carry an unmeasured immediate successor to click+1 and stop at second-next -2. Clip to recording. Independently measured c2 keeps y; illegal pair combinations fail. c2 searches beyond its original fast window. Untested y is -1, not observed death.";
    std::vector<Measurement> scores(macro.inputs.size());
    for(std::size_t i=0;i<scores.size();++i)if(bounds[i].effective)scores[i].accurateWidth=2*run.radius+1;
    for(auto const& p:run.pairs)applyPairWidths(scores,p,run.radius);
    auto summary=matjson::Value::array();
    for(std::size_t i=0;i<scores.size();++i)if(scores[i].accurateWidth){auto value=eventRef(macro,i);value["value"]=*scores[i].accurateWidth;summary.push(value);}
    j["frame-windows"]=summary;
    return atomicWrite(accurateDirectory()/(run.id+".fwaccurate.json"),j);
}
std::vector<fs::path> macroFiles(){return files(macroDirectory(),".fwmacro.json");}
std::vector<fs::path> profileFiles(std::string const& hash){
    auto out=files(profileDirectory(),".fww.json");
    std::erase_if(out,[&](auto const& p){
        return !p.filename().string().starts_with(hash+"-");
    });
    return out;
}
Result<Macro> readMacro(fs::path const& path) {
    auto data=file::readJson(asp::fs::Path::fromStdPath(path));
    if(!data) return Err("Cannot read macro: {}",data.unwrapErr());
    try {
        return Ok(decodeMacro(data.unwrap()));
    }catch(std::exception const& e){return Err("Malformed native macro: {}",e.what());}
}
Result<Macro> readMacroImport(fs::path const& path,std::string const& level){
    std::error_code error;
    auto size=fs::file_size(path,error);
    if(error)return Err("Cannot open selected macro: {}",error.message());
    if(size>64*1024*1024)return Err("Macro file is larger than 64 MiB");
    auto data=file::readString(asp::fs::Path::fromStdPath(path));
    if(!data)return Err("Cannot read macro: {}",data.unwrapErr());
    auto name=fwc::pathText(path.stem());
    if(name.ends_with(".gdr"))name.resize(name.size()-4);
    try{return Ok(decodeMacroImport(data.unwrap(),std::move(name),level));}
    catch(std::exception const& e){return Err("Cannot import macro: {}",e.what());}
}
Result<> writeMacro(fs::path const& p,Macro const& m){return atomicWrite(p,encodeMacro(m));}
std::string macroHash(Macro const& m){
    return fwc::digest256(canonicalMacro(m).dump()).toString();
}
fs::path profilePath(std::string const& hash,Config const& c,std::string const& level,int accurateVersion,int solverVersion,double distance){return profileDirectory()/profileFileName(hash,c,level,accurateVersion,solverVersion,distance);}
Result<> writeProfile(Profile const& p,Macro const& macro) {
    try {
        double distance=p.pathDistance.value_or(DefaultPathDistance);
        auto level=p.level.empty()?macro.level:p.level;
        return atomicWrite(profilePath(p.hash,p.config,level,p.accurateVersion,p.solverVersion,distance),encodeProfile(p,macro,distance));
    }catch(std::exception const& e){return Err("Cannot save results: {}",e.what());}
}
Result<Profile> readProfile(fs::path const& path,Macro const& macro,std::string const& currentLevel) {
    auto data=file::readJson(asp::fs::Path::fromStdPath(path));if(!data)return Err("Cannot read results: {}",data.unwrapErr());
    try {return Ok(decodeProfile(data.unwrap(),macro,macroHash(macro),currentLevel));}
    catch(std::exception const& e){return Err("Malformed results: {}",e.what());}
}
Result<std::optional<Profile>> findProfile(Macro const& macro,Config const& config,std::string const& level,double distance){
    if(config.optimize)return Ok(std::optional<Profile>{});
    auto path=profilePath(macroHash(macro),config,level,4,SolverVersion,distance);
    std::error_code ec;
    if(!fs::exists(path,ec)){
        // Only accept a revisionless cache with the CURRENT solver version,
        // and only on the macro's original recorded revision.
        if(level==macro.level)path=profilePath(macroHash(macro),config,"",4,SolverVersion,distance);
        if(!fs::exists(path,ec)){
            if(config.compareRelease){auto original=config;original.compareRelease=false;auto base=findProfile(macro,original,level,distance);if(!base)return base;if(base.unwrap())base.unwrap()->config=config;return base;}
            return Ok(std::optional<Profile>{});
        }
    }
    auto loaded=readProfile(path,macro,level);
    if(!loaded)return Err("{}",loaded.unwrapErr());
    if(loaded.unwrap().config!=config)return Err("Saved profile configuration differs from the requested settings, including CBF bisection precision");
    if(loaded.unwrap().pathDistance!=distance)return Err("Saved profile recovery distance differs from the expected distance");
    return Ok(std::optional<Profile>{loaded.unwrap()});
}
} // namespace fwc
