#pragma once
#include <cstdint>
#include <string_view>

// Ownership of an ordinary skin cape between the native model and the cloth.
namespace physics_pro::wearables::masking {
// A Persona cape may be resolved by the client without embedding its pixels
// in the serialized skin. Metadata permits a lookup, never a native mask.
enum class CapeSource { None, Embedded, Client };
inline CapeSource capeSource(bool width,bool height,std::string_view id,bool onClassic) noexcept {
    if(width && height)return CapeSource::Embedded;
    if(onClassic || (!id.empty() && id!="00000000-0000-0000-0000-000000000000"))
        return CapeSource::Client;
    return CapeSource::None;
}
// The player model is built before the cloth is drawn. Decide from unanswered
// builds instead of ticks: several ticks can pass between two frames, and a
// new cape has no earlier draw at all. Without a draw the native cape returns.
class CapeLease {
    // An animation update can advance the serial within one build. This covers
    // two whole frames.
    static constexpr unsigned limit=4;
    static constexpr std::uint64_t patience=2;
    std::int64_t serial{};
    std::uint64_t since{};
    unsigned waiting{};
public:
    // True while the native cape must stay hidden. Repeat calls are free.
    bool hides(std::int64_t frame,std::uint64_t tick) {
        if(waiting>limit)return false;
        if(!waiting || frame!=serial) {
            serial=frame;since=tick;++waiting;
        } else if(tick>since+patience) waiting=limit+1; // the serial has stopped
        return waiting<=limit;
    }
    // If this build already let the native cape through, defer the first
    // recovered cloth draw until the next build can hide the native one.
    bool beginDraw() {
        if(waiting<=limit)return true;
        answered();
        return false;
    }
    // The cloth was submitted, or the whole player is hidden on purpose.
    void answered() {waiting=0;}
    void failed() {waiting=limit+1;}
};
// The stock player definition binds this empty picture to its cape. It loads
// like any other texture, so drawing it would only hide the real cape.
inline bool placeholderCape(std::string_view path) {
    constexpr std::string_view empty="textures/entity/cape_invisible";
    auto ends=[&](std::string_view suffix){
        if(path.size()<suffix.size())return false;
        auto tail=path.substr(path.size()-suffix.size());
        for(size_t i=0;i<tail.size();++i){
            char c=tail[i];
            if(c=='\\')c='/';
            if(c>='A' && c<='Z')c=char(c-'A'+'a');
            if(c!=suffix[i])return false;
        }
        return true;
    };
    if(ends(".png"))path.remove_suffix(4);
    return ends(empty);
}
// A named texture alone can be an unused resource on a capeless skin.
// Only infer a cape without skin metadata from a selected cape geometry.
inline bool capeGeometry(std::string_view name) noexcept {
    return name=="geometry.cape" || name=="cape";
}
inline bool usableCape(std::string_view path,bool bodyAtlas,bool equipped=false) {
    // An uploaded skin may have a live texture without a resource-pack path.
    return !bodyAtlas && (equipped || !path.empty()) && !placeholderCape(path);
}
}
