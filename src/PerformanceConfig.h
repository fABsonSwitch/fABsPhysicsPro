#pragma once
#include "Performance.h"
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace physics_pro::performance {
inline constexpr char fileName[]="performance.json";
using Json=nlohmann::json;
inline Limits parse(Json const& data) {
    if(!data.is_object()) throw std::invalid_argument("expected a performance settings object");
    auto integer=[&](char const* key,int initial,int low,int high){
        if(!data.contains(key)) return initial;
        auto const& value=data.at(key);
        if(!value.is_number_integer() || value<low || value>high) throw std::invalid_argument(key);
        return value.get<int>();
    };
    (void)integer("version",1,1,1);
    Limits result;
    result.cpuThreads=integer("cpuThreads",0,0,jobs::maximum);
    result.clothThreads=integer("clothThreads",0,0,jobs::maximum);
    result.cleanupOutsideRange=data.value("cleanupOutsideRange",false);
    result.collisionChecksPerBody=integer("collisionChecksPerBody",pairMaximum,0,pairMaximum);
    result.activeBanners=integer("activeBanners",bannerMaximum,0,bannerMaximum);
    result.weatherParticles=integer("weatherParticles",weatherMaximum,1,weatherMaximum);
    result.weatherSpawnsPerTick=integer("weatherSpawnsPerTick",weatherMaximum,1,weatherMaximum);
    return result;
}
inline Limits load(std::filesystem::path const& directory) {
    namespace fs=std::filesystem;
    auto const file=directory/fileName;
    if(!fs::exists(file)) return {};
    if(!fs::is_regular_file(file) || fs::is_symlink(file) || fs::file_size(file)>262144)
        throw std::invalid_argument("expected a regular performance settings file up to 256 KiB");
    std::ifstream in(file,std::ios::binary);
    if(!in) throw std::runtime_error("cannot open performance settings");
    return parse(Json::parse(in));
}
}
