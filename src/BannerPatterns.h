#pragma once
#include "BlockDebrisDraw.h"
#include <optional>
#include <span>

namespace physics_pro::cloth::banner::patterns {
using debris::Vec;
using debris::draw::Vertex;
using RGB=uint32_t;
inline constexpr size_t maxLayers=16;
struct Signature {
    unsigned base{};
    size_t count{};
    std::array<uint8_t,maxLayers> ids{},dyes{};
    bool operator==(Signature const&) const=default;
};
inline std::optional<Signature> identify(unsigned base,std::span<uint8_t const> ids,
                                         std::span<uint8_t const> dyes) {
    // Plain flags have no overlays. Keep the existing base-colour path
    // independent of any unused dye entries on the block actor.
    if(ids.empty() && base<=15)return Signature{base};
    if(base>15 || ids.size()!=dyes.size() || ids.size()>maxLayers) return {};
    Signature result{base,ids.size()};
    for(size_t i=0;i<ids.size();++i) {
        if(dyes[i]>15) return {};
        result.ids[i]=ids[i];
        result.dyes[i]=dyes[i];
    }
    return result;
}

// Tile order in the Bedrock 26.60 banner sheet. Resolve the name from the
// client's registry rather than assuming a numeric pattern ID is a UV index.
inline constexpr std::string_view names[]={
    "base","border","bricks","circle","creeper","cross","curly_border","diagonal_left",
    "diagonal_right","diagonal_up_left","diagonal_up_right","flower","gradient","gradient_up",
    "half_horizontal","half_horizontal_bottom","half_vertical","half_vertical_right","mojang",
    "rhombus","skull","small_stripes","square_bottom_left","square_bottom_right",
    "square_top_left","square_top_right","straight_cross","stripe_bottom","stripe_center",
    "stripe_downleft","stripe_downright","stripe_left","stripe_middle","stripe_right",
    "stripe_top","triangle_bottom","triangle_top","triangles_bottom","triangles_top"
};
inline unsigned tile(std::string_view name) {
    for(std::string_view prefix:{"minecraft:","item.banner.","textures/entity/banner/banner_pattern_"})
        if(name.starts_with(prefix)) name.remove_prefix(prefix.size());
    for(unsigned i=1;i<std::size(names);++i) if(name==names[i]) return i;
    return 0;
}
inline RGB dye(unsigned index) {
    // Bedrock ItemColor starts with black. Java's palette starts with white.
    static constexpr RGB palette[]={0xf9fffe,0xf9801d,0xc74ebd,0x3ab3da,0xfed83d,0x80c71f,0xf38baa,0x474f52,
        0x9d9d97,0x169c9c,0x8932b8,0x3c44aa,0x835432,0x5e7c16,0xb02e26,0x1d1d21};
    return index<=15?palette[15-index]:0;
}
inline Vec tint(RGB rgb){return Vec{double(rgb>>16),double((rgb>>8)&255),double(rgb&255)}*(1./255.);}
inline RGB over(RGB base,RGB ink,unsigned alpha) {
    RGB result=0;
    for(auto shift:{0u,8u,16u}) {
        auto a=(base>>shift)&255u,b=(ink>>shift)&255u;
        result|=((a*(255-alpha)+b*alpha+127)/255)<<shift;
    }
    return result;
}

struct Atlas {
    std::span<uint8_t const> pixels;
    bool bottomFirst=false;
    unsigned alpha(unsigned index,unsigned x,unsigned y) const {
        x+=64*(index%8)+1;
        y+=64*(index/8)+1;
        return pixels[4*((bottomFirst?511-y:y)*512+x)+3];
    }
    bool layout() const {
        // Reject placeholders, upside-down sheets and unrelated textures.
        return alpha(0,0,0)==255 && alpha(0,19,39)==255 &&
               alpha(34,10,2)>128 && alpha(34,10,37)==0 && alpha(27,10,37)>128 &&
               alpha(27,10,2)==0 && alpha(31,2,18)>128 && alpha(31,17,18)==0 &&
               alpha(33,2,18)==0 && alpha(33,17,18)>128;
    }
    static std::optional<Atlas> read(unsigned w,unsigned h,std::span<uint8_t const> bytes) {
        if(w!=512 || h!=512 || bytes.size()!=512*512*4 || !bytes.data())return {};
        Atlas atlas{bytes};
        auto top=atlas.layout();
        atlas.bottomFirst=true;
        if(atlas.layout()==top) return {};
        atlas.bottomFirst=!top;
        return atlas;
    }
};
struct Design {
    std::array<RGB,20*40> color{};
    bool compose(Signature const& sig,std::span<unsigned const> tiles,Atlas const& atlas) {
        if(!sig.count || sig.count>maxLayers || sig.count!=tiles.size() || sig.base>15 ||
           atlas.pixels.size()!=512*512*4 || !atlas.layout()) return false;
        color.fill(dye(sig.base));
        for(size_t i=0;i<tiles.size();++i) {
            if(!tiles[i] || tiles[i]>=std::size(names) || sig.dyes[i]>15) return false;
            auto rgb=dye(sig.dyes[i]);
            bool visible=false,clear=false;
            for(unsigned y=0;y<40;++y) for(unsigned x=0;x<20;++x) {
                auto a=atlas.alpha(tiles[i],x,y);
                auto& pixel=color[y*20+x];
                pixel=over(pixel,rgb,a);
                visible|=a>0;
                clear|=a<255;
            }
            if(!visible || !clear) return false;
        }
        return true;
    }
    // Each fitted cell spans 2.5 texels per axis. Split only mixed cells
    // at whole texel boundaries. The reverse side reuses these positions.
    bool paint(std::vector<Vertex>& vertices,size_t start) const {
        if(start>vertices.size() || vertices.size()-start!=8*16*6) return false;
        auto paintPixel=[](std::array<Vertex,6>& face,RGB rgb){
            auto ink=tint(rgb);
            for(auto& v:face) v.color=v.color.times(ink);
        };
        constexpr double edge[2][4]={{0,.4,.8,1},{0,.2,.6,1}};
        for(unsigned cell=0;cell<128;++cell) {
            // makePattern emits columns first, in bottom-left to top-left order.
            unsigned const x=cell/16,y=cell%16,base=(y*5/2)*20+x*5/2;
            size_t const index=start+6*cell;
            std::array<Vertex,6> face;
            std::copy_n(vertices.data()+index,6,face.begin());
            auto const a=face[0].position,b=face[1].position,c=face[2].position,d=face[5].position;
            bool flat=(a+c-b-d).sq()<=1.e-9;
            auto const mid=color[base+21];
            bool same=true;
            for(unsigned j=0;j<3;++j) for(unsigned i=0;i<3;++i) same&=color[base+20*j+i]==mid;
            if(same || !flat) {
                // Preserve the original triangles at sharp folds.
                paintPixel(face,mid);
                std::copy(face.begin(),face.end(),vertices.data()+index);
                continue;
            }
            auto corner=[&](unsigned i,unsigned j){
                return d+(c-d)*edge[x%2][i]+(a-d)*edge[y%2][j];
            };
            for(unsigned j=0;j<3;++j) for(unsigned i=0;i<3;++i) {
                auto sub=face;
                sub[0].position=sub[3].position=corner(i,j+1);
                sub[1].position=corner(i+1,j+1);
                sub[2].position=sub[4].position=corner(i+1,j);
                sub[5].position=corner(i,j);
                paintPixel(sub,color[base+20*j+i]);
                if(!i && !j)std::copy(sub.begin(),sub.end(),vertices.data()+index);
                else vertices.insert(vertices.end(),sub.begin(),sub.end());
            }
        }
        return true;
    }
};
}
