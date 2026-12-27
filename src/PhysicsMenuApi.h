#pragma once
#include "PhysicsMenuSchema.h"
#include <cstdint>
#include <string>

namespace physics_pro::menu {
inline constexpr char modId[]="fABsPhysicsPro";

// Prefix of the ModMenuBE v1 C table through unregister. Later versions append entries.
struct Api {
    using Text=char const*;
    using Action=void(*)(void*);
    template<class T> using Get=T(*)(void*);
    template<class T> using Set=void(*)(void*,T);
    uint32_t version,structSize;
    int (*beginScreen)(Text,Text);
    int (*addCategory)(Text,Text,Text);
    int (*addHeader)(Text,Text);
    int (*addBool)(Text,Text,Text,Text,Get<int>,Set<int>,void*);
    int (*addInt)(Text,Text,Text,Text,int64_t,int64_t,Get<int64_t>,Set<int64_t>,void*);
    int (*addFloat)(Text,Text,Text,Text,double,double,double,Text,Get<double>,Set<double>,void*);
    int (*addString)(Text,Text,Text,Text,uint32_t,void(*)(void*,char*,uint32_t),Set<Text>,void*);
    int (*addEnum)(Text,Text,Text,Text,Text,Get<int64_t>,Set<int64_t>,void*);
    int (*addButton)(Text,Text,Text,Text,Action,void*);
    int (*setOnSave)(Text,Action,void*);
    int (*setExternalScreen)(Text,Action,void*);
    int (*setMetadata)(Text,Text);
    int (*unregister)(Text);

    bool usable() const {
        return version>=1 && structSize>=sizeof(Api) && beginScreen && addCategory && addHeader &&
               addBool && addInt && addFloat && addEnum && addButton && setOnSave && unregister;
    }
};

inline std::string fieldId(Option const& option) {
    std::string id=std::string(option.file)+option.path;
    for(auto& c:id) if(c=='.' || c=='-' || c==' ' || c=='/') c='_';
    return id;
}

template<class Handler>
bool addControl(Api const& api,Option const& option,void* user) {
    auto const& c=option.control;
    auto key=fieldId(option);
    auto id=key.c_str(),label=option.label,tip=option.tip;
    switch(c.kind) {
    case Kind::Toggle:
        return api.addBool(modId,id,label,tip,Handler::template get<int>,Handler::template set<int>,user)!=0;
    case Kind::Integer:
        return api.addInt(modId,id,label,tip,int64_t(c.low),int64_t(c.high),
                          Handler::template get<int64_t>,Handler::template set<int64_t>,user)!=0;
    case Kind::Slider:
        return api.addFloat(modId,id,label,tip,c.low,c.high,c.step,c.step<.01?"%.3f":"%.2f",
                            Handler::template get<double>,Handler::template set<double>,user)!=0;
    case Kind::Choice:
        return api.addEnum(modId,id,label,tip,c.labels,Handler::template get<int64_t>,
                           Handler::template set<int64_t>,user)!=0;
    }
    return false;
}
}
