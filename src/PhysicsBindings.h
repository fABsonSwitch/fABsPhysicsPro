#pragma once
#include "BlockDebrisGrabKey.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace physics_pro::controls {
inline constexpr int menuDefault=0x76; // Windows VK_F7
inline constexpr int guiDefault=0x75; // Windows VK_F6
enum Action : size_t { Grab,Menu,Debug,Gui,Toggle,Count };
struct Keys {
    std::array<int,Count> code{0,menuDefault,0,guiDefault};
    Keys()=default;
    explicit Keys(int grab) {
        code[Grab]=grab;
        if(grab==menuDefault) code[Menu]=0;
        if(grab==guiDefault) code[Gui]=0;
    }
    bool valid() const {
        for(size_t i=0;i<Count;++i) {
            if(!debris::grab::validKey(code[i])) return false;
            for(size_t j=0;j<i;++j) if(code[i] && code[i]==code[j]) return false;
        }
        return true;
    }
    bool choose(Action which,int key) {
        if(which>=Count) return false;
        auto updated=*this;
        updated.code[which]=key;
        if(!updated.valid()) return false;
        *this=updated;
        return true;
    }
};

struct Choices {
    std::vector<int> codes;
    std::string labels;
    explicit Choices(Keys const& existing) {
        auto add=[&](int code,std::string text) {
            codes.push_back(code);labels+=text;labels.push_back('\0');
        };
        add(0,"Unbound");
        for(int i='A';i<='Z';++i) add(i,std::string(1,char(i)));
        for(int i='0';i<='9';++i) add(i,std::string(1,char(i)));
        for(int i=1;i<=12;++i) if(i!=8) add(0x6f+i,"F"+std::to_string(i));
        add(0x25,"Left");add(0x26,"Up");add(0x27,"Right");add(0x28,"Down");
        add(0x24,"Home");add(0x23,"End");add(0x21,"Page Up");add(0x22,"Page Down");
        for(int i=0;i<10;++i) add(0x60+i,"Numpad "+std::to_string(i));
        // Never remap an imported key solely because it is outside the picker.
        for(int code:existing.code) if(code && !index(code)) add(code,"VK "+std::to_string(code));
    }
    int64_t index(int code) const {
        auto it=std::find(codes.begin(),codes.end(),code);
        return it==codes.end()?0:int64_t(it-codes.begin());
    }
};

// Called under the input lock. Latch configured gameplay edges only. Never
// cancel game input. Down repeats stay disarmed until a release is observed.
struct Shortcuts {
    Keys keys;
    std::array<bool,Count> held{},pending{};
    bool armed=false;
    bool menuEvent(int key,bool down,bool cancelled,bool eligible) {
        if(!key || keys.code[Gui]!=key) return false;
        bool const fire=eligible && !cancelled && down && !held[Gui];
        held[Gui]=down;
        return fire;
    }
    void bind(Keys const& value) {
        if(keys.code==value.code) return;
        keys=value;
        held={};pending={};armed=false;
    }
    void event(int key,bool down,bool cancelled) {
        if(!key) return;
        if(key==debris::grab::escapeCode && down) {pending={};armed=false;return;}
        for(auto action:{Menu,Debug,Toggle}) if(keys.code[action]==key) {
            if(cancelled) pending[action]=false;
            else if(down && !held[action] && armed) pending[action]=true;
            held[action]=down;
        }
    }
    struct Press {bool menu{},debug{},toggle{};};
    Press poll(bool gameplay) {
        Press out;
        if(gameplay && armed) out={pending[Menu],pending[Debug],pending[Toggle]};
        armed=gameplay && !out.menu;
        pending={};
        return out;
    }
};

enum Part : size_t { Weather,Debris,Liquid,Smoke,Parts };
struct Sample {
    std::array<double,Parts> ms{};
    double total{};
    size_t bodies{},weather{};
    bool grabbing=false;
};
struct Average {
    Sample sum{};
    unsigned count=0;
    Sample add(Sample const& sample) {
        sum.total+=sample.total;
        for(size_t i=0;i<Parts;++i) sum.ms[i]+=sample.ms[i];
        ++count;
        Sample display=sample;
        display.total=sum.total/count;
        for(size_t i=0;i<Parts;++i) display.ms[i]=sum.ms[i]/count;
        if(count==10) {sum={};count=0;}
        return display;
    }
};
}
