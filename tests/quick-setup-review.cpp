#include "QuickSetupReview.h"
#include <cassert>
#include <iostream>
#if __has_include(<nlohmann/json.hpp>)
#include "QuickSetupTab.h"
#include <chrono>
#endif

namespace {
using namespace physics_pro::menu;
namespace q=physics_pro::menu::quick;

void checkCards() {
    struct Current { bool visible=true; double value{}; };
    std::array<Current,q::count> fields{};
    for(size_t i=0;i<fields.size();++i) fields[i].value=options[i].control.initial;
    for(size_t card=0;card<q::cards.size();++card) {
        for(int64_t choice=0;choice<=q::cards[card].last;++choice) {
            q::Draft draft;
            assert(draft.choose(q::Topic(card),choice));
            auto committed=fields;
            size_t number=0;
            assert(draft.confirm(committed,[&](size_t i,double after){
                q::Draft proposed;
                assert(proposed.choose(q::Topic(card),choice));
                auto row=q::review(proposed,fields,number++);
                assert(row.field==i && row.setting.find(options[i].label)!=std::string::npos);
                auto const& control=options[i].control;
                assert(row.values==q::describe(control,fields[i].value)+" -> "+q::describe(control,after));
            }));
            assert(draft.pendingComplete && draft.finishPending);
        }
    }
    auto const kind=q::index("block-debris.json","/client/blockSettings/Physics Type");
    auto const life=q::index("block-debris.json","/client/blockSettings/Lifetime");
    fields[life].value=1.25;
    q::Draft blocks;
    assert(blocks.choose(q::Topic::Blocks,4));
    assert(q::review(blocks,fields,0).values=="Fractured -> Crumbled");
    assert(q::review(blocks,fields,1).values=="1.25 -> 4");
    assert(q::review(blocks,fields,2).field==kind);
    fields[kind].value=4;
    assert(q::review(blocks,fields,0).setting.starts_with("1/1 "));
    fields[life].visible=false;
    assert(q::review(blocks,fields,0).setting=="Preset unavailable");
    assert(!blocks.confirm(fields,[](size_t,double){assert(false);}));
    blocks.action=q::Action::ResetProgress;
    assert(blocks.confirm(fields,[](size_t,double){assert(false);}));
    assert(!blocks.pendingComplete && blocks.finishPending && fields[life].value==1.25);
}

#if __has_include(<nlohmann/json.hpp>)
using T=Api::Text;
struct Line {
    void (*get)(void*,char*,uint32_t);
    Api::Set<T> set;
    void* user;
    std::string read() const {
        char out[129]{};
        get(user,out,128);
        return out;
    }
};
std::map<std::string,Line> lines;
int failures{};
void checkProgress() {
    auto dir=fs::temp_directory_path()/("fpp-review-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(dir));
    struct Cleanup {
        fs::path path;
        ~Cleanup(){std::error_code ec;fs::remove_all(path,ec);}
    } cleanup{dir};

    auto const path=dir/q::marker;
    auto const smoke=dir/"smoke.json";
    std::ofstream(smoke)<<R"({"smokeMode":"OFF","extra":9})";
    auto const original=contents(smoke);
    q::Tab tab;
    Store store;
    std::mutex mutex;
    Api api{};
    api.addCategory=[](T,T,T){return 1;};
    api.addHeader=[](T,T){return 1;};
    api.addEnum=[](T,T,T,T,T,Api::Get<int64_t>,Api::Set<int64_t>,void*){return 1;};
    api.addButton=[](T,T,T,T,Api::Action,void*){return 1;};
    api.addString=[](T,T id,T,T,uint32_t,void(*get)(void*,char*,uint32_t),Api::Set<T> set,void* p) {
        lines[id]={get,set,p};
        return 1;
    };
    auto report=[](std::string_view,char const*){++failures;};
    auto open=[&]() {
        store.open(dir,report);
        tab.open(store,mutex,[](size_t,double){assert(false);},report);
        assert(tab.add(api));
    };
    auto reset=[&]() {
        tab.select(&tab,2);
        tab.select(&tab,3);
        assert(tab.action(&tab)==2);
        tab.commit(&tab);
        assert(tab.action(&tab)==0 && tab.draft.finishPending && !tab.draft.pendingComplete);
    };
    open();
    auto const& row=lines.at("quick_review");
    auto const& values=lines.at("quick_values");
    tab.set(&tab.slots[size_t(q::Topic::Smoke)],4);
    assert(values.read()=="Off -> Volumetric (CPU)");
    values.set(values.user,"Overwrite");
    assert(values.read()=="Off -> Volumetric (CPU)");
    char tiny[]="xy";
    row.get(row.user,nullptr,0);
    row.get(row.user,tiny,1);
    assert(!tiny[0] && tiny[1]=='y');
    tab.set(&tab.slots[size_t(q::Topic::Dynamic)],1);
    auto const first=row.read();
    assert(first.starts_with("1/2 "));
    tab.advance(&tab);
    assert(row.read().starts_with("2/2 "));
    tab.advance(&tab);
    assert(row.read()==first && store.save(report)==0 && !fs::exists(path));
    tab.select(&tab,1);
    assert(values.read()=="Setup last next launch");
    tab.select(&tab,2);
    assert(values.read()=="Setup first next launch");
    tab.reset(&tab);
    assert(row.read()=="No setting changes");
    reset();
    tab.saved();
    assert(!fs::exists(path) && !tab.draft.finishPending && !failures);

    for(bool pro:{false,true}) {
        std::ofstream(path)<<Json{{"version",1},{"quickSetupProCompleteV2",pro},{"quickSetupNormalComplete",true},{"keep",8}};
        open();
        auto const before=contents(path);
        assert(tab.completion.done==pro);
        tab.set(&tab.slots[size_t(q::Topic::Smoke)],4);
        reset();
        tab.reset(&tab);
        assert(row.read()=="Pending save");
        store.editor.dirty=true;
        tab.saved();
        assert(contents(path)==before);
        store.editor.dirty=false;
        tab.saved();
        auto result=Json::parse(contents(path));
        assert(result["keep"]==8 && result["quickSetupNormalComplete"]==false && result["quickSetupProCompleteV2"]==false);
        open();
        assert(!tab.completion.done && contents(smoke)==original && !failures);
    }
    reset();
    tab.select(&tab,1);
    tab.commit(&tab);
    tab.saved();
    open();
    assert(tab.completion.done);
    reset();
    std::ofstream(path)<<"external";
    tab.saved();
    assert(failures==1 && tab.draft.finishPending && contents(path)=="external" && contents(smoke)==original);
}
#endif
}
int main() {
    checkCards();
    std::cout<<"Quick setup preview checks passed\n";
#if __has_include(<nlohmann/json.hpp>)
    checkProgress();
    std::cout<<"Quick setup reset and save checks passed\n";
#endif
}
