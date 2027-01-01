#include "OceanQuadStreams.h"
#include <cassert>
#include <iostream>
#include <vector>
namespace oq=physics_pro::ocean_quad;

template<class T>
struct Handle {
    T data{};
    T* operator->() { return &data; }
    T& operator*() { return data; }
};
struct V {
    float x{},y{},z{};
    V operator+(V b) const {return {x+b.x,y+b.y,z+b.z};}
    V operator-(V b) const {return {x-b.x,y-b.y,z-b.z};}
    V operator*(float b) const {return {x*b,y*b,z*b};}
    bool operator==(V const&) const =default;
};
struct Info { Handle<V> centroid; uint8_t facing{}; };
template<class T> using Stream=Handle<std::vector<T>>;
struct Data {
    Stream<V> mPositions,mTextureUVs[3];
    Stream<uint32_t> mColors;
    Stream<int> mNormals,mTangents,mGeoType,mBoneId0s,mMERS,mPBRTextureIndices;
};
struct Tess {
    Handle<Data> mMeshData;
    Stream<Info> mQuadInfoList;
    uint32_t mCount=12,mMaxVertexCount=12;
};

static void checkPatterns() {
    oq::Pattern plan;
    size_t builds=0;
    for(int k=0;k<256;++k) {
        oq::ts::Levels levels{{1+k/64,1+k/16%4,1+k/4%4,1+k%4}};
        oq::Patch original;
        bool built=original.build(levels);
        assert(plan.build(levels)==built);
        if(!built) { assert(!plan.count && !plan.samples && k==0);continue; }
        assert(plan.count==original.count);
        auto const& samples=*plan.samples;
        assert(samples.points<=25 && samples.faces==plan.count);
        std::array<bool,25> seen{};
        for(size_t f=0;f<plan.count;++f)for(int j=0;j<4;++j) {
            auto i=samples.corners[f][j];
            assert(i<samples.points);
            assert(samples.weights[i]==oq::ts::weights(original.quads[f][j]));
            seen[i]=true;
        }
        for(size_t i=0;i<samples.points;++i) {
            assert(seen[i]);
            for(size_t j=0;j<i;++j) assert(samples.weights[i]!=samples.weights[j]);
        }
        if(k==255)assert(samples.points==25 && samples.faces==16);
        ++builds;
    }
    assert(builds==255);
    assert(!plan.build({{4,4,4,5}}) && !plan.count && !plan.samples);
    assert(!plan.build({{0,1,1,1}}) && !plan.count && !plan.samples);
    std::cout<<"Verified all 256 water layouts, unique samples and exact original interpolation order\n";
}

int main() {
    checkPatterns();
    Tess t;
    auto& d=*t.mMeshData;
    d.mColors->assign(12,0xa0112233u);
    d.mNormals->assign(12,8);
    d.mGeoType->assign(12,12);
    for(int i=0;i<3;++i) {
        float y=float(i);
        for(auto v:{V{1,y,0},V{1,y,1},V{0,y,1},V{0,y,0}}) {
            d.mPositions->push_back(v);
            d.mTextureUVs[0]->push_back(v*.125f);
        }
        t.mQuadInfoList->push_back({{{.5f,y,.5f}},uint8_t(3+i)});
    }
    oq::Candidate plans[2]{};
    plans[0].source=0;
    plans[1].source=8;
    assert(plans[0].patch.build({{4,4,4,4}}));
    assert(plans[1].patch.build({{3,4,2,1}}));
    size_t const extra=4*(plans[0].patch.count+plans[1].patch.count-2);
    auto const before=*d.mPositions;
    assert(!oq::replace(t,plans,2,extra));
    assert(*d.mPositions==before && t.mCount==12);
    t.mMaxVertexCount=0;
    assert(!oq::replace(t,plans,2,extra+4));
    assert(oq::replace(t,plans,2,extra));
    assert(t.mCount==12+extra && t.mQuadInfoList->size()==t.mCount/4);
    assert(d.mPositions->size()==t.mCount && d.mGeoType->size()==t.mCount);
    assert(d.mPBRTextureIndices->empty() && d.mTextureUVs[1]->empty());
    for(size_t i=0;i<t.mCount;++i) {
        auto const v=(*d.mPositions)[i];
        assert(v.x>=0 && v.x<=1 && v.z>=0 && v.z<=1);
        assert(v.y==(i<4?0.f:i<8?1.f:i<12?2.f:i<72?0.f:2.f));
        assert((*d.mColors)[i]==0xa0112233u);
        assert((*d.mNormals)[i]==8 && (*d.mGeoType)[i]==12);
        assert((*d.mTextureUVs[0])[i]==v*.125f);
        auto& meta=(*t.mQuadInfoList)[i/4];
        assert(meta.facing==3+int(v.y));
        if(i>=4 && i<8) assert(v==before[i]);
        if(i%4==0) {
            V sum{};
            for(int j=0;j<4;++j) sum=sum+(*d.mPositions)[i+j];
            assert(*meta.centroid==sum*.25f);
        }
    }
    std::cout<<"Validated two expanded faces, append-only streams and metadata, preserved middle face and empty channels\n";
}
