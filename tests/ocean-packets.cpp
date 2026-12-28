#include "OceanPackets.h"
#include "RippleBridge.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>

// The shader decoder is compiled here unchanged through these two types.
struct vec2 {float x,y;};
struct vec4 {
    union {float x,r;}; union {float y,g;}; union {float z,b;}; union {float w,a;};
    vec4(float p,float q,float s,float t):x(p),y(q),z(s),w(t) {}
};
#include "../shaders/ocean_packets.glsl"

using namespace physics_pro;
namespace op=ocean_packets;
namespace {
uint64_t failures=0;
void check(bool ok,char const* what) {
    if(!ok && ++failures<12) std::cout<<"FAIL "<<what<<'\n';
}
float byte(float c) {return std::floor(c*255.f+.5f);}
template<class M> vec4 color(M const& m) {return {byte(m.r),byte(m.g),byte(m.b),byte(m.a)};}
template<class M> vec2 tile(M const& m) {
    auto one=[](float n){float const uv=n/2048.f;return std::floor(std::floor(uv*2048.f+.5f)*.5f);};
    return {one(m.u),one(m.v)};
}
template<class M> vec4 receive(M const& m) {return fppOceanPacket(color(m),tile(m));}

// Conditions of the current receivers. main() confirms this text is unchanged.
bool classic(int r,int g,int b,int a) {return r==251 && g>=131 && g<=133 && a>=128 && b>=1;}
bool layered(int r,int g,int,int a) {return r==251 && g>=134 && g<=138 && a>=128;}
bool wind(int r,int g,int b,int a) {
    return (r==251 && g==140 && b>=128 && (a==252 || a==253 || (a==251 && b==128))) ||
           (r==251 && g==139 && b==243 && a==253);
}
std::string file(std::string const& path) {
    std::ifstream in(path,std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in),{}},out;
    for(char c:text) if(c!=' ' && c!='\r' && c!='\n') out+=c;
    return out;
}
}
int main(int argc,char** argv) {
    // Every legal motion and foam combination, and every legal weather one.
    uint64_t count=0;
    op::Codes base{100,100,100,0,75,25,80,50};
    auto verify=[&](op::Codes const& c,op::Kind kind) {
        auto const sent=op::packets(c)[kind];
        auto const got=receive(sent);
        auto const cpu=op::controls(c);
        float const a=kind==op::Motion?cpu.height:kind==op::Foam?cpu.foamAmount:cpu.clear;
        float const b=kind==op::Motion?cpu.speed:kind==op::Foam?cpu.foamOpacity:cpu.rain;
        float const d=kind==op::Motion?cpu.scale:kind==op::Foam?0.f:cpu.thunder;
        check(got.x==a && got.y==b && got.z==d && got.w==751.f+float(kind),"round trip");
        ++count;
    };
    for(uint32_t h=0;h<=200;++h) for(uint32_t s=0;s<=300;++s) for(uint32_t x=10;x<=200;++x) {
        auto c=base;c.height=h;c.speed=s;c.scale=x;verify(c,op::Motion);
    }
    for(uint32_t x=0;x<=200;++x) for(uint32_t y=0;y<=200;++y) {
        auto c=base;c.foamAmount=x;c.foamOpacity=y;verify(c,op::Foam);
    }
    for(uint32_t x=0;x<=300;++x) for(uint32_t y=0;y<=300;++y) for(uint32_t z=0;z<=300;++z) {
        auto c=base;c.clear=x;c.rain=y;c.thunder=z;verify(c,op::Weather);
    }
    std::cout<<count<<" packets round tripped\n";

    op::Controls const defaults;
    // Both sides use the snapped value. The 0.01 multiply may move a default by
    // one float step from its literal, but height, speed and scale stay exactly 1.
    auto const start=*op::snapped(defaults);
    check(start.height==1.f && start.speed==1.f && start.scale==1.f && start.clear==0.f,"neutral defaults exact");
    auto near=[](float x,float y){return x==y || std::nextafter(x,y)==y;};
    check(near(start.rain,.75f) && near(start.thunder,.25f) && near(start.foamAmount,.8f) &&
          near(start.foamOpacity,.5f),"other defaults within one float step");
    for(auto field:{&op::Controls::height,&op::Controls::speed,&op::Controls::scale,&op::Controls::clear,
                    &op::Controls::rain,&op::Controls::thunder,&op::Controls::foamAmount,&op::Controls::foamOpacity}) {
        for(float bad:{-.01f,3.01f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}) {
            auto c=defaults;c.*field=bad;
            check(!op::packets(c) && !op::snapped(c),"invalid controls refused");
        }
        for(int n=10;n<=200;++n) {
            auto c=defaults;c.*field=float(n/100.);
            auto once=op::snapped(c);
            check(once && op::snapped(*once)==once,"snapping is stable");
        }
    }
    auto low=defaults;low.scale=.09f;
    check(!op::packets(low),"scale minimum enforced");

    // Spare payload bits and out of range codes must be rejected.
    check(receive(op::packet(op::Foam,80u|50u<<8|1u<<16)).w==0.f,"spare foam bit rejected");
    check(receive(op::packet(op::Motion,100u|100u<<8|100u<<17|1u<<25)).w==0.f,"spare motion bit rejected");
    check(receive(op::packet(op::Motion,201u|100u<<8|100u<<17)).w==0.f,"height range rejected");
    check(receive(op::packet(op::Weather,301u)).w==0.f,"weather range rejected");

    // Every color this format can send, against every existing receiver.
    for(int g=141;g<=143;++g) for(int b=128;b<256;++b)
        check(!classic(251,g,b,253) && !layered(251,g,b,253) && !wind(251,g,b,253),"color collision");
    // The decoder accepts nothing outside that space, for a payload valid in every kind.
    for(int r=0;r<256;++r) for(int g=0;g<256;++g) for(int a=0;a<256;++a) for(int b:{0,127,128,255}) {
        if(r!=251 && r!=250 && r!=252 && r!=0 && r!=255) continue;
        bool const ours=r==251 && g>=141 && g<=143 && a==253 && b>=128;
        auto const got=fppOceanPacket({float(r),float(g),float(b),float(a)},{10.f,0.f});
        check(ours || got.w==0.f,"decoder color bounds");
    }
    // Existing senders never decode as an ocean packet.
    for(uint32_t i=0;i<1048576;i+=257) check(receive(ripple::WindMarker(float(i)*360.f/1048576.f).packet()).w==0.f,"wind");
    for(double s=0;s<524288;s+=37.3) for(bool e:{false,true}) check(receive(*ripple::phaseMarker(s,e)).w==0.f,"time");
    check(receive(ripple::pauseMarker()).w==0.f,"pause");

    std::string const root=argc>1?argv[1]:".";
    auto contains=[&](char const* path,std::string text) {
        std::erase(text,' ');
        check(file(root+"/"+path).find(text)!=std::string::npos,path);
    };
    contains("shaders/ripple_receive.glsl","code.r != 251.0 || code.g < 131.0 || code.g > 133.0 || code.a < 128.0 || code.b < 1.0");
    contains("shaders/layer_receive.glsl","code.r!=251.0 || code.g<134.0 || code.g>138.0 || code.a<128.0");
    contains("tools/export_ripples.py","tag.r==251.0 && tag.g==140.0 && tag.b>=128.0 && (tag.a==252.0 || tag.a==253.0 || (tag.a==251.0 && tag.b==128.0))");
    contains("tools/export_ripples.py","all(equal(tag,vec4(251,139,243,253)))");
    std::cout<<"Ocean packet checks finished, failures "<<failures<<'\n';
    return failures!=0;
}
