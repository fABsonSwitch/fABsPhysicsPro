// How much of the mob shows through our
// alpha-blended flames, from the front, using the shape of the shipped masks.
#include "husk-model.h"
#include <cstdio>
using namespace physics_pro;
static double mask(unsigned tile,double x,double y) {
    if(tile>=64) return 0;
    double const t=6.283185307*tile/64,h=.5-.5*y,curl=h*(.24*std::sin(4*t-8*h)+.12*std::cos(7*t-14*h));
    double mass=0;auto unit=[](double n){return std::clamp(n,0.,1.);};
    for(int side=-1;side<2;++side) {
        double const tip=.82+.09*std::cos(3*t+side*2.2)-.13*std::abs(side),q=(h-.065)/(tip-.065);
        if(q<=0 || q>=1) continue;
        double const u=x-curl-side*(.32+.07*std::sin(6*t-9*h+side));
        double const r=(side?.25:.43)*std::pow(std::sin(3.14159265*q),.52)*(1.22-.86*q);
        mass=std::max(mass,unit(1-std::abs(u)/r)*unit(7*q)*unit(6*(1-q))*(1-.18*std::abs(side)));
    }
    return unit(mass*1.5);
}
static double measure(char const* name,flames::Body const& body,double scale,bool thin=true) {
    smoke::Settings quiet;quiet.smokeMode="OFF";
    flames::Domain d;std::vector<double> through;double top=0,side=0;
    smoke::Source const s[]{{smoke::Kind::BurningActor,{0,70+.95*scale,0},{},42,{.3*scale,.95*scale,.3*scale}}};
    size_t live=0;int frames=0;
    for(int i=0;i<200;++i) {
        d.tick({0,71,4},s,quiet,false,[](debris::Vec){return false;},{},std::span<flames::Body const>(&body,1));
        if(i<60 || i%5) continue;
        ++frames;live+=d.particles().size();
        std::vector<flames::FrameSprite> rows;
        for(auto const& p:d.particles()) {
            auto a=flames::appearance(p,d.settings,1);
            if(!thin && flames::flame(p.type)) a.alpha/=flames::actorCoverage(p.seed);
            if(a.alpha>=.003) rows.push_back(a);
        }
        auto ray=[&](double x,double y) {
            double t=1;
            for(auto const& a:rows) {
                double const u=(x-a.center.x)/(a.width*.5),v=(a.center.y-y)/(a.height*.5);
                if(std::abs(u)<1 && std::abs(v)<1) t*=1-a.alpha*mask(a.tile,u,v);
            }
            return t;
        };
        for(int a=0;a<12;++a) for(int b=0;b<24;++b) through.push_back(ray((-.25+.5*(a+.5)/12)*scale,70+1.95*scale*(b+.5)/24));
        for(double y=70;y<76;y+=.05) if(ray(0,y)<.5) top=std::max(top,y-70);
        for(double x=0;x<3;x+=.05) if(ray(x,70+scale)<.5) side=std::max(side,x);
    }
    std::sort(through.begin(),through.end());
    std::printf("%-26s live %4zu, mob visible: median %5.1f%%, best tenth %5.1f%%; over half hidden up to %.1f high, %.1f wide\n",
        name,live/size_t(frames),100*through[through.size()/2],100*through[through.size()*9/10],top,2*side);
    return through[through.size()/2];
}
static bool pileCoverage() {
    smoke::Settings quiet;quiet.smokeMode="OFF";
    flames::Domain d;
    std::vector<smoke::Source> pile;
    for(int i=0;i<64;++i)
        pile.push_back({smoke::Kind::BurningBody,{(i%8-3.5)*.15,70.1,(i/8-3.5)*.15},{},uint64_t(i+1),{.08,.08,.08}});
    if(flames::fragmentCoverage({12,70,0},pile)!=1.f || flames::fragmentCoverage(pile[0].p,{pile.data(),1})!=1.f) return false;
    size_t shown=0,all=0;
    double oldLight=0,newLight=0;
    for(int tick=0;tick<60;++tick) {
        d.tick({0,71,4},pile,quiet,false,[](debris::Vec){return false;});
        if(tick<25 || tick%3) continue;
        double a=1,b=1;
        for(auto p:d.particles()) {
            if(!flames::flame(p.type)) {if(p.occluded) return false;continue;}
            ++all;
            bool const visible=!p.occluded;
            if(visible) ++shown;
            else if(flames::appearance(p,d.settings,.5).alpha!=0) return false;
            p.occluded=false;
            auto const image=flames::appearance(p,d.settings,1);
            double const u=-2*image.center.x/image.width,v=2*(image.center.y-70.4)/image.height;
            if(std::abs(u)>1 || std::abs(v)>1) continue;
            double const transmission=1.-image.alpha*mask(image.tile,u,v);
            a*=transmission;
            if(visible) b*=transmission;
        }
        oldLight+=a;newLight+=b;
    }
    std::printf("pile: %zu / %zu flames drawn, mean centre transmission %.3f -> %.3f\n",shown,all,oldLight/11,newLight/11);
    return all>8000 && shown>300 && shown<all/4 && newLight>oldLight+1 && newLight<10;
}
int main() {
    auto const jointed=husk::jointed(false),plain=husk::plain();
    double const before=measure("jointed adult, before",husk::body(jointed,false),1,false);
    double const joined=measure("limbs joined only",husk::body(jointed,true),1,false);
    double const after=measure("jointed adult, after",husk::body(jointed,true),1);
    double const adult=measure("plain adult, after",husk::body(plain,true),1);
    double const small=measure("jointed half size, after",husk::body(jointed,true,.5),.5);
    bool const ok=pileCoverage() && before<.01 && joined<.02 && after>.2 && std::abs(after-adult)<.05 && small>.08;
    std::printf("fire cover: %s\n",ok?"passed":"FAILED");
    return ok?0:1;
}
