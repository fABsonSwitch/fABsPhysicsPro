#pragma once
#include "GuiPhysics.h"
#include <string_view>
#include <utility>

// Screen policy, row matching and pointer mapping for GUI physics. The native
// layout never moves: rows are transformed when drawn and the pointer is
// brought back through the same pose, as in the reference.
namespace physics_pro::gui {
enum class Menu { None, Pause, Other };
inline Menu menu(std::string_view name) {
    auto const dot=name.rfind('.');
    if(dot!=name.npos) {
        auto const space=name.substr(0,dot),screen=name.substr(dot+1);
        // "pause.pause_screen": the namespace has to belong to the screen.
        if(space.empty() || !screen.starts_with(space)) return Menu::None;
        name=screen;
    }
    if(name=="pause_screen") return Menu::Pause;
    for(auto known:{"start_screen","death_screen","disconnect_screen"}) if(name==known) return Menu::Other;
    return Menu::None;
}

struct Rect {
    Point origin,size;
    Point center() const {return origin+size*.5;}
    bool finite() const {return origin.finite() && size.finite();}
    bool contains(Point p) const {
        auto const q=p-origin;
        return q.x>=0 && q.x<size.x && q.y>=0 && q.y<size.y;
    }
    bool overlaps(Rect const& r) const {
        return origin.x<r.origin.x+r.size.x && r.origin.x<origin.x+size.x &&
               origin.y<r.origin.y+r.size.y && r.origin.y<origin.y+size.y;
    }
};

// The input can be an unnamed child inside a named button. Climb while the
// ancestors describe the same button, so all of its states move together.
inline size_t climb(std::span<Rect const> chain,double slack=4.) {
    size_t best=0;
    for(size_t i=1;i<chain.size();++i) {
        auto const& a=chain[0]; auto const& b=chain[i];
        auto const d=b.center()-a.center();
        if(!b.finite() || std::abs(b.size.x-a.size.x)>slack || std::abs(b.size.y-a.size.y)>slack ||
           std::abs(d.x)>slack || std::abs(d.y)>slack) break;
        best=i;
    }
    return best;
}
inline bool usable(Rect const& r,Point extent) {
    return r.finite() && r.origin.x>=0 && r.origin.y>=0 && r.size.x>=4 && r.size.y>=4 &&
           r.origin.x+r.size.x<=extent.x && r.origin.y+r.size.y<=extent.y &&
           r.size.x<=extent.x*.9 && r.size.y<=extent.y*.25;
}

enum class Draw { Image, Text };
// Row that owns something drawn in the native layout. Text may be wider than
// its button. Panels and backgrounds are larger than any row and stay put.
inline std::optional<size_t> owner(std::span<Body const> rows,Rect const& r,Draw kind) {
    if(!r.finite()) return {};
    for(size_t i=0;i<rows.size();++i) {
        auto const& w=rows[i].widget;
        if(!w.visible || !Rect{w.origin,w.size}.contains(r.center())) continue;
        if(r.size.y>w.size.y+4. || (kind==Draw::Image && r.size.x>w.size.x+4.)) continue;
        return i;
    }
    return {};
}

// x'=a*x+c*y+tx, y'=b*x+d*y+ty, equal to Pose::draw.
struct Affine {double a,b,c,d,tx,ty;};
inline Affine affine(Body const& body) {
    auto const u=body.pose.axis(),p=body.widget.center(),q=body.pose.center;
    return {u.x,u.y,-u.y,u.x,q.x-u.x*p.x+u.y*p.y,q.y-u.y*p.x-u.x*p.y};
}

// Pointer position in the native layout. Disabled rows also catch the pointer.
// A place vacated by its row maps outside the screen, so it cannot be clicked.
inline Point pointer(std::span<Body const> rows,Point extent,Point raw) {
    if(!raw.finite()) return raw;
    for(auto i=rows.rbegin();i!=rows.rend();++i)
        if(i->widget.visible && i->pose.contains(i->widget,raw)) {
            auto p=i->pose.local(i->widget,raw);
            auto const o=i->widget.origin,s=i->widget.size;
            // Stay inside after conversion to native single precision.
            constexpr double edge=1./64.;
            return {std::clamp(p.x,o.x+edge,o.x+s.x-edge),std::clamp(p.y,o.y+edge,o.y+s.y-edge)};
        }
    for(auto const& b:rows)
        if(b.widget.visible && Rect{b.widget.origin,b.widget.size}.contains(raw)) return extent+Point{16,16};
    return raw;
}

// Draws of one native batch. Everything that belongs to no row is forwarded at
// once. Row draws wait for the flush and are replayed under their own pose.
template<class Item> struct Queue {
    std::vector<std::pair<size_t,Item>> items;
    void add(size_t row,Item item) {items.emplace_back(row,std::move(item));}
    template<class Run> void drain(Run&& run) {
        auto taken=std::move(items);
        items.clear();
        for(size_t i=0;i<taken.size();) {
            size_t end=i+1;
            while(end<taken.size() && taken[end].first==taken[i].first) ++end;
            run(taken[i].first,std::span(taken).subspan(i,end-i));
            i=end;
        }
    }
};
}
