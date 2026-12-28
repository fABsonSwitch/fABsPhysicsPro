#include "GuiPhysics.h"
#include <cassert>
#include <iostream>
#include <limits>

using namespace physics_pro::gui;

static void coordinates() {
    Widget w{11,{10,20},{60,14}};
    Pose p{{120,90},0};
    assert(p.contains(w,{90,83}) && p.contains(w,{149.99,96.99}));
    assert(!p.contains(w,{150,90}) && !p.contains(w,{120,97}));
    p.angle=1.5707963267948966;
    assert(p.contains(w,{120,65}) && !p.contains(w,{135,90}));
    for(double a:{-.91,0.,.24,1.,3.51,12.}) {
        p.angle=a;
        Point const q{15,24};
        auto const drawn=p.draw(w,q);
        assert((q-p.local(w,drawn)).squared()<1.e-19);
        assert(p.contains(w,drawn) && !p.contains(w,w.center()));
    }
}

static void contacts() {
    Body a=Body::atRest({1,{0,0},{40,10}});
    Body b=Body::atRest({2,{39,0},{40,10}});
    double overlap{};
    Point normal{};
    assert(detail::pair(detail::Box(a),detail::Box(b),normal,overlap));
    assert(overlap==1 && normal.x==1);
    a.velocity={15,3};
    b.velocity={-5,0};
    detail::Contact contact{&a,&b,normal,{20,0},{-20,0}};
    for(int j=0;j<15;++j) contact.step();
    assert(std::abs(a.velocity.x-5)<1.e-8 && std::abs(b.velocity.x-5)<1.e-8);
    assert(std::abs(contact.tangent)<=contact.normal*.2 && contact.normal>0);
    assert(std::abs(a.spin)>0);
    b.pose.angle=1.5707963267948966;
    assert(!detail::pair(detail::Box(a),detail::Box(b),normal,overlap));
    b.pose.center.x=43;
    assert(detail::pair(detail::Box(a),detail::Box(b),normal,overlap));
}

static void lifecycle() {
    Screen sim(17);
    Point const view{400,240};
    Widget rows[]={{1,{20,20},{90,20}},{2,{30,25},{90,20},true,false},
                   {3,{30,25},{90,20},false,true}};
    assert(!sim.open(view,rows,true));
    sim.enable(true);
    assert(sim.mode()==State::Off && !sim.target({40,33}));
    assert(sim.open(view,rows));
    assert(!sim.target({40,33}));
    sim.enable(true);
    assert(sim.mode()==State::Moving && sim.target({40,33})==1);
    auto const initial=sim.snapshot().front();
    assert(initial.spin>=-5 && initial.spin<5 && std::abs(initial.velocity.x)<=50 &&
           std::abs(initial.velocity.y)<=50);
    assert(sim.snapshot().back().velocity.squared()==0);
    sim.advance(std::numeric_limits<double>::infinity());
    sim.advance(-1);
    assert(sim.snapshot().front().pose.angle==0);
    sim.close();
    assert(sim.snapshot().empty() && !sim.target({40,33}));
    rows[2].id=1;
    assert(!sim.open(view,rows));
    rows[2].id=3;
    rows[2].size.x=260;
    assert(!sim.open(view,rows));
    rows[2].size.x=std::numeric_limits<double>::quiet_NaN();
    assert(!sim.open(view,rows));
    assert(!sim.open({0,0},{}));
    std::vector<Widget> many(Screen::maxWidgets+1,{1,{10,10},{20,20}});
    assert(!sim.open(view,many));
}

static void path() {
    Screen sim(101);
    Widget widgets[]={{1,{95,80},{48,12}}};
    assert(sim.open({300,200},widgets));
    sim.enable(true);
    auto start=sim.snapshot().front();
    constexpr auto dt=1./120.;
    sim.advance(dt);
    auto const& b=sim.snapshot().front();
    auto v=start.velocity+Point{0,98.1*dt};
    assert((v-b.velocity).squared()<1.e-15);
    assert((start.pose.center+v*dt-b.pose.center).squared()<1.e-15);
    assert(std::abs(b.pose.angle-start.spin*dt)<1.e-10);
    for(int i=1;i<359;++i) sim.advance(dt);
    assert(sim.force().x==0 && sim.force().y==98.1);
    sim.advance(dt);
    double const g=std::sqrt(sim.force().squared());
    assert(g>=98.1 && g<=392.4 && sim.force().x!=0);
    assert(sim.target(b.pose.center)==1);
    sim.enable(false);
    assert(sim.mode()==State::Returning);
    auto const displaced=b.pose;
    sim.advance(.005);
    assert(std::abs(b.pose.angle-displaced.angle*.95)<1.e-10);
    assert((b.pose.center-b.widget.center()-(displaced.center-b.widget.center())*.95).squared()<1.e-10);
    assert(sim.target(b.pose.center)==1);
    for(int i=0;i<80;++i) sim.advance(.025);
    assert(sim.mode()==State::Off && !sim.target(b.pose.center));
    assert(b.pose.angle==0 && (b.pose.center-b.widget.center()).squared()==0);
}

static void bounds() {
    Screen a(3),b(3);
    Widget widgets[]={{1,{60,10},{90,18}},{2,{60,30},{90,18}},
                      {3,{60,50},{90,18}},{4,{100,80},{35,14}}};
    assert(a.open({240,160},widgets) && b.open({240,160},widgets));
    a.enable(true);
    b.enable(true);
    for(int frame=0;frame<900;++frame) {
        a.advance(1./60.);b.advance(1./60.);
        for(size_t k=0;k<a.snapshot().size();++k) {
            auto const& body=a.snapshot()[k];
            assert((body.pose.center-b.snapshot()[k].pose.center).squared()==0.);
            assert(body.velocity.finite() && std::isfinite(body.spin));
            for(auto x:{0.,body.widget.size.x}) for(auto y:{0.,body.widget.size.y}) {
                auto const p=body.pose.draw(body.widget,body.widget.origin+Point{x,y});
                assert(p.x>=-1.e-6 && p.y>=-1.e-6 && p.x<=240.000001 && p.y<=160.000001);
            }
        }
    }
    assert(a.open({260,180},widgets) && a.mode()==State::Off);
    for(auto const& body:a.snapshot()) assert(body.pose.angle==0);
}

int main() {
    Screen layer;
    Widget wide{1,{5,10},{155,15}};
    assert(layer.open({170,100},std::span(&wide,1),false,false));
    layer.enable(true);
    for(int i=0;i<510;++i) {
        layer.advance(1./60.);
        auto const& b=layer.snapshot().front();
        assert(!b.pose.angle && !b.spin && layer.target(b.pose.center)==1);
    }
    layer.enable(false);
    for(int i=0;i<90;++i) layer.advance(1./60.);
    assert(layer.mode()==State::Off && !layer.target(wide.center()));
    coordinates();
    contacts();
    lifecycle();
    path();
    bounds();
    std::cout<<"GUI physics transforms, hit tests, contacts, boundaries, timing and reset checked\n";
}
