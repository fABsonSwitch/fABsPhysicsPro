#pragma once
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/TessellatorQuadInfo.h"
#include "mc/deps/core_graphics/enums/PrimitiveMode.h"
#include "mc/world/level/BlockPos.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace physics_pro {
struct OceanQuadStats {
    uint64_t samples{}, supported{}, faces{}, up{}, down{};
    uint64_t mode{}, begin{}, positions{}, count{}, limit{}, indices{}, metadata{};
    uint64_t channels{}, flags{}, lastFace{}, order{}, facing{}, twoSided{};
};
namespace ocean_quad {
inline std::atomic_flag busy{};
inline OceanQuadStats stats{};
inline bool aligned(Tessellator const& tess,size_t begin,size_t end) {
    auto const& d=*tess.mMeshData;
    if(d.mMode!=mce::PrimitiveMode::QuadList || !d.mIndices->empty() || tess.mIndexPhase ||
       !tess.mTessellating || end<=begin || end-begin>32 || begin%4 || end%4 ||
       tess.mCount!=end || tess.mCurQuadVertex!=0) return false;
    if((tess.mBuildFaceData || !tess.mQuadInfoList->empty()) && tess.mQuadInfoList->size()!=end/4) return false;
    auto matches=[&](auto const& v){ return v.empty() || v.size()==end; };
    auto const& uv=d.mTextureUVs;
    return d.mColors->size()==end && uv[0]->size()==end && matches(*uv[1]) && matches(*uv[2]) &&
        matches(*d.mNormals) && matches(*d.mTangents) && matches(*d.mGeoType) && matches(*d.mBoneId0s) &&
        matches(*d.mPBRTextureIndices) && matches(*d.mMERS);
}
// Bit 0 of each corner is X and bit 1 is Z. Reject diagonal edges and slopes.
inline int winding(Tessellator const& tess,size_t start,BlockPos const& pos,int& order) {
    auto const& d=*tess.mMeshData;
    int seen=0,first=0,previous=0,windingSign=0;
    order=0;
    for(int c=0;c<4;++c) {
        auto const& p=(*d.mPositions)[start+c];
        float const x=p.x-float(pos.x&15),z=p.z-float(pos.z&15);
        int const a=x>.5f,b=z>.5f,key=a+2*b;
        auto const alpha=(*d.mColors)[start+c]>>24;
        if(!(std::abs(x-float(a))<=.002f && std::abs(z-float(b))<=.002f &&
             std::abs(p.y-float(pos.y&15)-8.f/9.f+.001f)<=.03f &&
             std::abs(p.y-(*d.mPositions)[start].y)<=.0001f) || alpha<128 || alpha>160 ||
             (seen&(1<<key))) return 0;
        if(c==0) first=key;
        else {
            if((previous^key)==3) return 0;
            if(c==2) windingSign=(previous/2-first/2)*(a-first%2)-(previous%2-first%2)*(b-first/2);
        }
        previous=key;
        seen|=1<<key;
        order=10*order+key+1;
    }
    return windingSign;
}
}

// Call only after the existing water clearance pass. No retained world or mesh references.
inline void observeOceanQuads(Tessellator const& tess,size_t begin,BlockPos const& pos) {
    using namespace ocean_quad;
    auto const& d=*tess.mMeshData;
    size_t const end=d.mPositions->size();
    if(end<=begin || busy.test_and_set(std::memory_order_acquire)) return;
    auto& s=stats;
    ++s.samples;
    bool const ok=aligned(tess,begin,end);
    if(ok) ++s.supported;
    bool capture=s.faces==0;
    if(ok) for(size_t i=begin;i<end;i+=4) {
        int order;
        int const sign=winding(tess,i,pos,order);
        if(!sign) continue;
        ++s.faces;
        ++(sign>0?s.up:s.down);
        s.lastFace=(i-begin)/4;
        s.order=order;
        if(!tess.mQuadInfoList->empty()) {
            auto const& info=(*tess.mQuadInfoList)[i/4];
            s.facing=info.facing;
            s.twoSided=info.twoFace;
        }
        capture=true;
    }
    if(capture) {
        s.mode=uint64_t(d.mMode);
        s.begin=begin;
        s.positions=end;
        s.count=tess.mCount;
        s.limit=tess.mMaxVertexCount;
        s.indices=d.mIndices->size();
        s.metadata=tess.mQuadInfoList->size();
        auto const& uv=d.mTextureUVs;
        auto const fields=std::array{uv[0]->size(),uv[1]->size(),uv[2]->size(),d.mColors->size(),
            d.mNormals->size(),d.mTangents->size(),d.mBoneId0s->size(),d.mGeoType->size(),
            d.mPBRTextureIndices->size(),d.mMERS->size()};
        s.channels=0;
        for(size_t i=0;i<fields.size();++i) s.channels|=uint64_t(fields[i]==end?1:fields[i]?2:0)<<(2*i);
        s.flags=uint64_t(tess.mBuildFaceData)+2*uint64_t(tess.mIndexPhase)+4*uint64_t(tess.mTessellating);
    }
    busy.clear(std::memory_order_release);
}
inline OceanQuadStats oceanQuadStats() {
    while(ocean_quad::busy.test_and_set(std::memory_order_acquire)) {}
    auto const result=ocean_quad::stats;
    ocean_quad::busy.clear(std::memory_order_release);
    return result;
}
}
