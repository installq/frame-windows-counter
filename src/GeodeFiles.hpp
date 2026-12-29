#pragma once
#include <Geode/utils/crypto.hpp>
#include <asp/fs/std.hpp>
namespace fwc {
inline geode::Sha256 digest256(std::string_view data){
    geode::Sha256Hasher hasher;
    hasher.update(data);
    return hasher.finish();
}
inline std::string pathText(std::filesystem::path const& path){
    auto value=path.u8string();
    return std::string(value.begin(),value.end());
}
inline std::string pathText(asp::fs::Path const& path){
    return pathText(path.toStdPath().unwrap());
}
}
