#include "GuiLayer.h"
#include <cstdio>
#include <string>

using namespace physics_pro::gui;
static int failures=0;
#define CHECK(x) do {if(!(x)) {++failures;std::printf("failed line %d: %s\n",__LINE__,#x);}} while(0)

static std::vector<Widget> layout() {
    std::vector<Widget> w;
    for(uint64_t i=0;i<6;++i) w.push_back({i+1,{140,60+24.*double(i)},{200,20},true,i!=4});
    return w;
}
static void screens() {
    CHECK(menu("pause_screen")==Menu::Pause && menu("pause.pause_screen")==Menu::Pause);
    for(auto s:{"start_screen","start.start_screen","death.death_screen","disconnect.disconnect_screen"}) CHECK(menu(s)==Menu::Other);
    for(auto s:{"","hud_screen","hud.hud_screen","inventory_screen","crafting.inventory_screen","chat_screen","settings_screen",
                "toast_screen","popup_dialog","world_loading_progress_screen","start_screen_extra","my_pause_screen",
                "other.pause_screen",".pause_screen","pause.","pause.pause_screen.x"}) CHECK(menu(s)==Menu::None);
}
static void rows() {
    std::vector<Rect> chain{{{101,51},{198,18}},{{100,50},{200,20}},{{100,50},{200,20}},{{100,50},{200,140}},{{0,0},{480,270}}};
    CHECK(climb(chain)==2);
    CHECK(climb(std::span(chain).first(1))==0);
    // Equal size at another place is a neighbour, not an ancestor.
    std::vector<Rect> far{{{100,50},{200,20}},{{100,74},{200,20}}};
    CHECK(climb(far)==0);
    Point const e{480,270};
    CHECK(usable({{100,50},{200,20}},e) && !usable({{-1,50},{200,20}},e) && !usable({{0,0},{480,270}},e));
    CHECK(!usable({{300,50},{200,20}},e) && !usable({{NAN,50},{200,20}},e) && !usable({{1,1},{3,20}},e));
    CHECK(Rect({{0,0},{10,10}}).overlaps({{9,9},{5,5}}) && !Rect({{0,0},{10,10}}).overlaps({{10,0},{5,5}}));
}
static void ownership() {
    Screen s;auto w=layout();CHECK(s.open({480,270},w));
    auto b=s.snapshot();
    CHECK(owner(b,{{140,60},{200,20}},Draw::Image)==0u);
    CHECK(owner(b,{{139,83},{202,22}},Draw::Image)==1u);          // focus border
    CHECK(owner(b,{{150,110},{16,16}},Draw::Image)==2u);          // icon
    CHECK(owner(b,{{100,136},{280,10}},Draw::Text)==3u);          // long centred label
    CHECK(!owner(b,{{100,136},{280,10}},Draw::Image));            // wide panel strip
    CHECK(!owner(b,{{0,0},{480,270}},Draw::Image));               // background
    CHECK(!owner(b,{{130,50},{220,160}},Draw::Image));            // panel behind the rows
    CHECK(!owner(b,{{20,20},{40,10}},Draw::Text) && !owner(b,{{NAN,60},{200,20}},Draw::Image));
}
static void transforms() {
    for(double angle:{0.,.3,-1.2,2.9,17.}) {
        Body b=Body::atRest({1,{140,60},{200,20}});
        b.pose={{222,131},angle};
        auto const m=affine(b);
        for(Point p:{Point{140,60},{340,80},{200,71},{0,0}}) {
            auto const q=b.pose.draw(b.widget,p);
            CHECK((Point{m.a*p.x+m.c*p.y+m.tx,m.b*p.x+m.d*p.y+m.ty}-q).squared()<1.e-18);
        }
        CHECK(std::abs(m.a*m.d-m.b*m.c-1.)<1.e-12);
    }
}
// Whatever is on top where the user points is what the native hit test sees.
static void pointers() {
    Point const e{480,270};
    Screen s(77);auto w=layout();CHECK(s.open(e,w,false,true));
    s.enable(true);
    bool turned=false;size_t on=0,vacated=0;
    for(int f=0;f<600;++f) {
        s.advance(1./60.);
        auto const b=s.snapshot();
        for(auto const& i:b) turned|=std::abs(std::remainder(i.pose.angle,3.141592653589793))>.2;
        if(f%10) continue;
        for(double x=2.3;x<e.x;x+=7) for(double y=1.7;y<e.y;y+=5) {
            Point const raw{x,y};
            size_t top=b.size(),native=b.size(),seen=b.size();
            auto const p=pointer(b,e,raw);
            for(size_t i=0;i<b.size();++i) {
                Rect const r{b[i].widget.origin,b[i].widget.size};
                if(b[i].pose.contains(b[i].widget,raw)) top=i;
                if(r.contains(raw)) native=i;
                if(r.contains({float(p.x),float(p.y)})) seen=i;
            }
            CHECK(seen==top);
            if(top<b.size()) ++on;
            else if(native<b.size()) {++vacated;CHECK(p.x>e.x && p.y>e.y);}
            else CHECK((p-raw).squared()==0.);
        }
    }
    CHECK(turned && on>100 && vacated>100);
    // Turning physics off returns the exact native layout and pointer.
    s.enable(false);
    for(int f=0;f<600 && s.mode()!=State::Off;++f) s.advance(1./60.);
    CHECK(s.mode()==State::Off);
    for(auto const& b:s.snapshot()) {
        CHECK((b.pose.center-b.widget.center()).squared()==0. && b.pose.angle==0.);
        auto const m=affine(b);CHECK(m.a==1. && m.b==0. && m.tx==0. && m.ty==0.);
    }
    Point const bad{NAN,2};CHECK(std::isnan(pointer(s.snapshot(),e,bad).x));
    auto hidden=layout();hidden[0].visible=false;
    CHECK(s.open(e,hidden));Point const at{150,65};
    CHECK((pointer(s.snapshot(),e,at)-at).squared()==0. && !owner(s.snapshot(),{{140,60},{200,20}},Draw::Image));
    // Too long to turn: the caller retries upright.
    std::vector<Widget> wide{{1,{40,60},{400,20}}};
    CHECK(!s.open(e,wide,false,true) && s.open(e,wide,false,false));
    s.enable(true);for(int f=0;f<200;++f) s.advance(1./60.);
    CHECK(s.snapshot()[0].pose.angle==0.);
}
static void queue() {
    Queue<std::string> q;
    q.add(2,"a");q.add(2,"b");q.add(0,"c");q.add(2,"d");
    std::string log;
    q.drain([&](size_t row,auto run){log+=char('0'+row);for(auto& [_,s]:run) log+=s;q.add(1,"late");});
    CHECK(log=="2ab0c2d" && q.items.size()==3);
    q.items.clear();q.drain([&](size_t,auto){log+="!";});
    CHECK(log=="2ab0c2d");
}
int main() {
    screens();rows();ownership();transforms();pointers();queue();
    std::printf("gui layer: %d failures\n",failures);
    return failures!=0;
}
