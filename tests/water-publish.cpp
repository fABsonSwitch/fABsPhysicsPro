// Synthetic files only. usage: publish-test NEW_FOLDER
#include "client/WaterLibrary.h"
#include <iostream>
#include <set>
#include <thread>
#include <vector>
using namespace physics_pro::water_library;
namespace {
int failed=0,cases=0;
fs::path root;
void put(fs::path const& p,std::string const& s) {std::ofstream(p,std::ios::binary)<<s;}
std::string get(fs::path const& p) {
    std::ifstream in(p,std::ios::binary);
    return fs::is_regular_file(p)?std::string(std::istreambuf_iterator<char>(in),{}):"<none>";
}
std::set<std::string> names(fs::path const& dir) {
    std::set<std::string> out;
    for(auto const& e:fs::directory_iterator(dir)) out.insert(e.path().filename().string());
    return out;
}
bool save(fs::path const& p,std::string const& data,std::string const& expected={}) {
    try {publish(p,data,expected);return true;} catch(std::exception const&) {return false;}
}
void verify(char const* what,bool ok) {std::cout<<(ok?"ok   ":"FAIL ")<<what<<"\n";failed+=!ok;}
// Each case has its own folder. allowed lists what may remain in it.
template<class F> void test(char const* name,std::set<std::string> allowed,F run) {
    auto const dir=root/std::to_string(++cases);
    check(fs::create_directory(dir),"case folder in use");
    verify(name,run(dir/"config.json"));
    if(names(dir)!=allowed) verify("  files left in the folder",false);
}
}
int main(int argc,char** argv) {
    if(argc!=2 || !fs::create_directory(root=argv[1])) return 100;
    auto const stage="config.json.fpp-staging";
    auto const lock="config.json.fpp-write-lock";
    test("old lock does not block updates",{"config.json",lock},[&](auto p){
        put(p,"old");put(p.parent_path()/lock,"leave in place");
        return save(p,"new","old") && get(p)=="new" && get(p.parent_path()/lock)=="leave in place";});
    test("create",{"config.json"},[](auto p){return save(p,"new") && get(p)=="new";});
    test("replace expected contents",{"config.json"},[](auto p){put(p,"old");return save(p,"new","old") && get(p)=="new";});
    test("leftover file, create",{"config.json",stage},[&](auto p){
        put(p.parent_path()/stage,"partial");return save(p,"new") && get(p)=="new" && get(p.parent_path()/stage)=="partial";});
    test("leftover file, replace twice",{"config.json",stage},[&](auto p){
        put(p,"old");put(p.parent_path()/stage,"partial");
        return save(p,"new","old") && save(p,"newer","new") && get(p)=="newer" && get(p.parent_path()/stage)=="partial";});
    test("leftover folder",{"config.json",stage},[&](auto p){
        put(p,"old");fs::create_directory(p.parent_path()/stage);return save(p,"new","old") && get(p)=="new";});
    test("stale expected contents refused",{"config.json"},[](auto p){put(p,"theirs");return !save(p,"new","old") && get(p)=="theirs";});
    test("stale refused beside leftover",{"config.json",stage},[&](auto p){
        put(p,"theirs");put(p.parent_path()/stage,"partial");
        return !save(p,"new","old") && get(p)=="theirs" && get(p.parent_path()/stage)=="partial";});
    test("existing target without expected refused",{"config.json"},[](auto p){put(p,"theirs");return !save(p,"new") && get(p)=="theirs";});
    test("missing target not created",{},[](auto p){return !save(p,"new","old") && !fs::exists(p);});
    test("simultaneous creates, one complete winner",{"config.json"},[](auto p){
        std::array<int,8> won{};std::vector<std::thread> all;
        auto text=[](int i){return std::string(200000,char('a'+i));};
        for(int i=0;i<8;++i) all.emplace_back([&,i]{won[i]=save(p,text(i));});
        for(auto& t:all) t.join();
        int wins=0,who=-1;
        for(int i=0;i<8;++i) if(won[i]) {++wins;who=i;}
        return wins==1 && get(p)==text(who);});
    std::cout<<failed<<" failed\n";
    return failed;
}
