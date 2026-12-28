#include "PhysicsMenuStore.h"
#include <chrono>
#include <iostream>

using namespace physics_pro::menu;
namespace {
int failures=0;
void check(bool ok,char const* what) {
    if(!ok) {++failures;std::cout<<"FAIL "<<what<<'\n';}
}
size_t indexOf(std::string_view file,std::string_view path) {
    for(size_t i=0;i<std::size(options);++i)
        if(file==options[i].file && path==options[i].path) return i;
    throw std::logic_error("option missing");
}
void write(fs::path const& path,std::string const& text) {
    std::ofstream out(path,std::ios::binary);
    out<<text;
}
}
int main() {
    auto dir=fs::temp_directory_path()/("menu-recovery-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(dir);
    int reports=0;
    auto report=[&](std::string_view,char const*){++reports;};
    Store store;

    // The client accepts partial files, so their controls must stay available.
    write(dir/"cloth.json",R"({"version":1,"leashLength":7.5,"future":4})");
    write(dir/"ocean-detail.json",R"({"version":1,"oceanTessellation":false})");
    store.open(dir,report);
    auto const leash=indexOf("cloth.json","/leashLength"),smooth=indexOf("cloth.json","/clothSmoothShading");
    auto const distance=indexOf("ocean-detail.json","/oceanTessellationDistance");
    check(!reports,"partial files load");
    check(store.fields[leash].visible && store.fields[leash].value==7.5,"existing cloth value kept");
    check(store.fields[smooth].visible && store.fields[smooth].value==0,"missing cloth value defaults");
    check(store.fields[distance].visible && store.fields[distance].value==64,"missing ocean distance defaults");
    if(store.fields[smooth].visible) {
        store.fields[smooth].value=1;
        check(store.save(report)==1,"partial file saves");
        auto saved=Json::parse(contents(dir/"cloth.json"));
        check(saved.size()==4 && saved.at("clothSmoothShading")==true && saved.at("leashLength")==7.5 &&
              saved.at("future")==4,"only the edited key is added");
    }
    // Other files still report a missing field.
    write(dir/"config.json",R"({"version":1,"oceanPhysics":true})");
    reports=0;
    store.open(dir,report);
    check(reports==1,"strict files stay strict");
    write(dir/"config.json",R"({"version":1,"oceanPhysics":true,"oceanParticles":true})");

    auto const ocean=indexOf("config.json","/oceanParticles");
    auto const folder=dir/"config.json.menu-tmp";
    auto age=[&](std::chrono::seconds s) {
        fs::last_write_time(folder,fs::file_time_type::clock::now()-s);
    };
    auto attempt=[&](size_t expected,char const* what) {
        store.open(dir,report);
        store.fields[ocean].value=!store.fields[ocean].value;
        auto const target=store.fields[ocean].value;
        auto const old=contents(dir/"config.json");
        check(store.save(report)==expected,what);
        store.open(dir,report);
        check(expected ? store.fields[ocean].value==target : contents(dir/"config.json")==old,what);
    };
    fs::create_directory(folder);
    attempt(0,"fresh write folder is respected");
    write(folder/"settings","{");
    age(std::chrono::hours(1));
    attempt(1,"abandoned write folder is recovered");
    check(!fs::exists(folder),"recovered folder removed");
    fs::create_directory(folder);
    age(std::chrono::hours(1));
    attempt(1,"empty abandoned folder is recovered");
    fs::create_directory(folder);
    write(folder/"settings","{");
    write(folder/"notes.txt","mine");
    age(std::chrono::hours(1));
    attempt(0,"folder with other files is untouched");
    check(fs::exists(folder/"notes.txt") && fs::exists(folder/"settings"),"other files kept");
    fs::remove_all(dir);
    std::cout<<"Menu recovery checked, failures "<<failures<<'\n';
    return failures!=0;
}
