#pragma once
#include "OceanSubdivision.h"
#include <new>
#include <type_traits>

namespace physics_pro::ocean_quad {
struct Candidate {
    size_t source{};
    Patch patch{};
};
template<class Mesh>
bool replace(Mesh& tess,Candidate const* plans,size_t num,size_t extra) {
    auto& d=*tess.mMeshData;
    size_t const original=d.mPositions->size();
    if(!plans || !num || num>2 || !fits(original,extra,tess.mMaxVertexCount)) return false;
    size_t required=0;
    for(size_t i=0;i<num;++i) {
        auto const& p=plans[i];
        if(p.source%4 || p.source>=original || original-p.source<4 || !p.patch.count ||
           p.patch.count>p.patch.quads.size() || (i && plans[i-1].source>=p.source)) return false;
        required+=4*(p.patch.count-1);
    }
    if(required!=extra) return false;
    auto const end=original+extra;
    auto reserve=[&](auto& stream) {
        if(!stream.empty() && stream.capacity()<end)
            stream.reserve(std::min<size_t>(65532,std::max(end,stream.capacity()+stream.capacity()/2)));
    };
    auto& uv=d.mTextureUVs;
    auto& info=*tess.mQuadInfoList;
    // Complete all potentially allocating operations before replacing any face.
    try {
        reserve(*d.mPositions); reserve(*d.mColors);
        reserve(*d.mNormals); reserve(*d.mTangents);
        reserve(*d.mBoneId0s); reserve(*d.mMERS);
        reserve(*d.mGeoType); reserve(*d.mPBRTextureIndices);
        for(auto& channel:uv) reserve(*channel);
        if(!info.empty() && info.capacity()<end/4)
            info.reserve(std::min<size_t>(16383,std::max(end/4,info.capacity()+info.capacity()/2)));
    } catch(std::bad_alloc const&) { return false; }

    size_t cursor=original;
    for(size_t f=0;f<num;++f) {
        auto const& patch=plans[f].patch;
        auto const start=plans[f].source;
        auto const total=cursor+(patch.count-1)*4;
        auto index=[&](size_t face){return face==0 ? start : cursor+4*(face-1);};
        auto write=[&](auto& stream,auto convert) {
            if(stream.empty()) return;
            using T=typename std::remove_reference_t<decltype(stream)>::value_type;
            std::array<T,4> saved{};
            std::copy_n(stream.begin()+start,4,saved.begin());
            stream.resize(total);
            for(size_t i=0;i<patch.count;++i) for(size_t j=0;j<4;++j) {
                auto const w=ts::weights(patch.quads[i][j]);
                stream[index(i)+j]=convert(saved,w);
            }
        };
        auto nearest=[](auto const& s,auto const& w) {return s[std::max_element(w.begin(),w.end())-w.begin()];};
        auto linear=[](auto const& s,auto const& w){return s[0]*w[0]+s[1]*w[1]+s[2]*w[2]+s[3]*w[3];};
        auto& positions=*d.mPositions;
        write(positions,[](auto const& s,auto const& w) {
            // Difference form keeps the original flat Y exactly.
            return s[3]+(s[0]-s[3])*w[0]+(s[1]-s[3])*w[1]+(s[2]-s[3])*w[2];
        });
        write(*d.mColors,color);
        write(*uv[0],linear);
        write(*uv[1],linear);
        write(*uv[2],linear);
        write(*d.mNormals,nearest);
        write(*d.mTangents,nearest);
        write(*d.mBoneId0s,nearest);
        write(*d.mMERS,nearest);
        write(*d.mGeoType,nearest);
        write(*d.mPBRTextureIndices,nearest);
        if(!info.empty()) {
            auto const saved=info[start/4];
            info.resize(total/4);
            for(size_t i=0;i<patch.count;++i) {
                size_t k=index(i);
                auto& meta=info[k/4];
                meta=saved;
                auto c=(positions[k]+positions[k+1]+positions[k+2]+positions[k+3])*.25f;
                *meta.centroid={c.x,c.y,c.z};
            }
        }
        cursor=total;
    }
    // Every interpolated position and UV lies in its original face bounds.
    tess.mCount=uint32_t(end);
    return true;
}
}
