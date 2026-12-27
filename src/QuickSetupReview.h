#pragma once
#include "QuickSetup.h"
#include <charconv>
#include <cstring>

namespace physics_pro::menu::quick {
struct Review {
    std::string setting,values;
    size_t field=count;
};

inline std::string describe(Control const& control,double value) {
    if(!control.accepts(value)) return "?";
    if(control.kind==Kind::Toggle) return value==0?"Off":"On";
    if(control.kind==Kind::Choice) {
        auto label=control.labels;
        for(int64_t i=0;i<int64_t(value);++i) label+=std::strlen(label)+1;
        return label;
    }
    char buf[48];
    auto number=std::to_chars(buf,buf+sizeof(buf),value);
    return number.ec==std::errc{}?std::string(buf,number.ptr):"?";
}

// Compare against the current menu, including unsaved edits in other tabs.
// Preview and confirmation use identical UI indices, even for ordinal gaps.
template<class Fields>
Review review(Draft const& draft,Fields const& fields,size_t cursor) {
    Preview targets{};
    if(!draft.preview(fields,targets)) return {"Preset unavailable","Clear choices"};
    if(draft.action==Action::Skip) return {"Skip setup and keep current settings?","Setup last next launch"};
    if(draft.action==Action::ResetProgress) return {"Reset setup progress and keep settings?","Setup first next launch"};
    size_t total=0;
    for(size_t i=0;i<count;++i)
        if(targets[i] && fields[i].value!=*targets[i]) ++total;
    if(!total) {
        if(draft.finishPending)
            return {"Pending save",draft.pendingComplete?"Setup last next launch":"Setup first next launch"};
        return {"No setting changes","Setup last if confirmed"};
    }
    size_t const selected=cursor%total;
    size_t position=0;
    for(size_t i=0;i<count;++i) {
        if(!targets[i] || fields[i].value==*targets[i] || position++!=selected) continue;
        auto const& option=options[i];
        return {
            std::to_string(selected+1)+"/"+std::to_string(total)+" "+option.tab+" / "+option.label,
            describe(option.control,fields[i].value)+" -> "+describe(option.control,*targets[i]),
            i
        };
    }
    return {"Preset unavailable","Clear choices"};
}
}
