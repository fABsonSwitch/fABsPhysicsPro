#pragma once
#include <array>
#include <cstdint>
#include <memory>

namespace physics_pro::dynamic_blocks {
// One synchronous scan of Bedrock's immutable palette. No world positions,
// neighbour checks or pointers survive the scan. Store negative matches too.
template<class State,class Rule>
class BlockScanCache {
    struct Entry {
        State const* state{};
        Rule const* match{};
    };
    std::array<Entry,64> entries{};
public:
    template<class Resolve>
    Rule const* find(State const& state,Resolve&& resolve) {
        auto const* key=std::addressof(state);
        auto const address=reinterpret_cast<std::uintptr_t>(key);
        auto& entry=entries[((address>>4)^(address>>11)) & (entries.size()-1)];
        if(entry.state!=key) entry={key,resolve(state)};
        return entry.match;
    }
};
}
