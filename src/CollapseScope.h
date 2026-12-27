#pragma once
#include "BlockDebrisCollapse.h"
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace physics_pro::debris::collapse {
// No editor preset or debris option grants permission to remove blocks.
struct Scope {
    std::string level;
    int dimension{};
    Pos lo{},hi{};
    bool matches(std::string_view id,int dim) const {
        return !level.empty() && id==level && dim==dimension;
    }
    bool contains(Pos p) const {
        if(level.empty())return false;
        for(int i=0;i<3;++i) if(p[i]<lo[i] || p[i]>hi[i]) return false;
        return true;
    }
    static std::optional<Scope> read(nlohmann::json const& data) {
        if(!data.is_object() || !data.contains("enabled") || !data.at("enabled").is_boolean() ||
           !data.at("enabled").get<bool>() || !data.contains("levelId") || !data.at("levelId").is_string())
            return {};
        Scope s;
        // Validate before narrowing to unsigned or enabling any world hooks.
        if(data.contains("materials") && data.at("materials")!="basic" && data.at("materials")!="terrain")
            return {};
        for(auto key:{"operatorsOnly","dropBlocks"})
            if(data.contains(key) && !data.at(key).is_boolean())return {};
        auto bounded=[&](char const* key,double maximum){
            if(!data.contains(key))return true;
            auto const& value=data.at(key);
            return value.is_number_integer() && value.get<double>()>=0. && value.get<double>()<=maximum;
        };
        if(!bounded("collapseSpeed",1200.) || !bounded("maxCollapseObjects",10000.))return {};
        s.level=data.at("levelId").get<std::string>();
        if(s.level.find_first_not_of(" \t\r\n")==std::string::npos || s.level.find('\0')!=std::string::npos)
            return {};
        if(data.contains("dimension")) {
            auto const& d=data.at("dimension");
            if(!d.is_number_integer() || d.get<double>()<0 || d.get<double>()>2)return {};
            s.dimension=d.get<int>();
        }
        for(auto key:{"min","max"}) {
            if(!data.contains(key))return {};
            auto const& a=data.at(key);
            if(!a.is_array() || a.size()!=3)return {};
            for(auto const& c:a)
                if(!c.is_number_integer() || c.get<double>() < -30000000. || c.get<double>() > 30000000.)return {};
        }
        s.lo=data.at("min").get<Pos>();
        s.hi=data.at("max").get<Pos>();
        if(!s.contains(s.lo))return {};
        return s;
    }
};
}
