#pragma once
#include "PhysicsBindings.h"
#include "PhysicsMenuStore.h"
#include <cstdio>
#include <fstream>

namespace physics_pro::controls {
using menu::Json;
using menu::require;
namespace fs=std::filesystem;
inline constexpr char fileName[]="controls.json";
inline constexpr char blockFile[]="block-debris.json";
inline constexpr char menuKey[]="physicsMenuKeyCode";
inline constexpr char debugKey[]="debugOverlayKeyCode";
inline constexpr char guiKey[]="guiPhysicsKeyCode";
inline constexpr char toggleKey[]="togglePhysicsKeyCode";

struct Profile {
    Keys saved,draft;
    std::string original;
    bool editable=false;
    using Report=void(*)(std::string_view,char const*);

    void open(fs::path const& directory,int grab,Report report) {
        saved=Keys(grab);draft=saved;original.clear();editable=false;
        try {
            auto const file=directory/fileName;
            if(fs::exists(file)) {
                require(fs::file_size(file)<=65536,"file too large");
                original=menu::contents(file);
                auto data=Json::parse(original);
                require(data.is_object() && data.at("version").is_number_integer() && data.at("version")==1,
                        "unknown controls version");
                auto code=[&](char const* key,int fallback){
                    if(!data.contains(key)) return fallback;
                    auto const& value=data.at(key);
                    require(value.is_number_integer() && value>=0 && value<=254 &&
                            debris::grab::validKey(value.get<int>()),"invalid key code");
                    return value.get<int>();
                };
                int const debug=code(debugKey,0);
                int const gui=code(guiKey,guiDefault);
                int const toggle=code(toggleKey,0);
                // An implicit menu shortcut must yield to a saved assignment.
                bool const taken=debug==menuDefault || gui==menuDefault || toggle==menuDefault;
                int const menu=code(menuKey,taken?0:saved.code[Menu]);
                saved.code[Menu]=menu && menu!=grab?menu:0;
                saved.code[Debug]=debug!=grab && debug!=menu?debug:0;
                saved.code[Gui]=0;
                saved.choose(Gui,gui);
                saved.choose(Toggle,toggle);
            }
            draft=saved;editable=true;
        } catch(std::exception const& e) {
            saved.code[Menu]=saved.code[Debug]=saved.code[Gui]=saved.code[Toggle]=0;
            draft=saved;
            report(fileName,e.what());
        }
    }
    static int grabCode(menu::Store const& store) {
        if(!store.originals.contains(blockFile)) return 0;
        auto const data=menu::menuDocument(blockFile,store.originals.at(blockFile));
        return data.contains("input")?data.at("input").value("grabKeyCode",0):0;
    }
    void persist(menu::Store& store,Report report) {
        if(!draft.valid()) return;
        bool const changedGrab=saved.code[Grab]!=draft.code[Grab];
        if(changedGrab) {
            try {
                auto& bytes=store.originals.at(blockFile);
                auto data=menu::menuDocument(blockFile,bytes);
                data["input"]["grabKeyCode"]=draft.code[Grab];
                menu::validate(blockFile,data);
                auto updated=data.dump(4)+"\n";
                menu::replaceFile(store.directory/blockFile,bytes,updated);
                bytes=std::move(updated);
                saved.code[Grab]=draft.code[Grab];
            } catch(std::exception const& e) {report(blockFile,e.what());}
        }
        // Make an implicit shortcut suppressed by a grab conflict stay unbound
        // after the grab key moves, including on the next game start.
        if(editable && (saved.code[Menu]!=draft.code[Menu] || saved.code[Debug]!=draft.code[Debug] ||
                        saved.code[Gui]!=draft.code[Gui] || saved.code[Toggle]!=draft.code[Toggle] ||
                        (changedGrab && (!original.empty() || draft.code[Menu]!=menuDefault || draft.code[Gui]!=guiDefault)))) {
            try {
                auto const file=store.directory/fileName;
                auto data=original.empty()?Json::object():Json::parse(original);
                data["version"]=1;
                data[menuKey]=draft.code[Menu];
                data[debugKey]=draft.code[Debug];
                data[guiKey]=draft.code[Gui];
                data[toggleKey]=draft.code[Toggle];
                auto updated=data.dump(4)+"\n";
                require(updated.size()<=65536,"file too large");
                if(!original.empty()) menu::replaceFile(file,original,updated);
                else {
                    auto folder=file;
                    folder+=".menu-tmp";
                    auto temp=folder/"settings";
                    require(menu::claimFolder(folder),"another settings write is in progress");
                    std::error_code ec;
                    try {
                        std::ofstream out(temp,std::ios::binary);
                        out.exceptions(std::ios::failbit|std::ios::badbit);
                        out<<updated;
                        out.close();
                        // A file created by another editor must never be replaced.
#if defined(_WIN32)
                        require(::_wrename(temp.c_str(),file.c_str())==0,"cannot create controls file");
#else
                        fs::create_hard_link(temp,file);
#endif
                    } catch(...) {
                        fs::remove(temp,ec);fs::remove(folder,ec);
                        throw;
                    }
                    fs::remove(temp,ec);fs::remove(folder,ec);
                }
                original=std::move(updated);
                saved.code[Menu]=draft.code[Menu];
                saved.code[Debug]=draft.code[Debug];
                saved.code[Gui]=draft.code[Gui];
                saved.code[Toggle]=draft.code[Toggle];
            } catch(std::exception const& e) {report(fileName,e.what());}
        }
    }
    Keys resolved() const {
        auto result=saved;
        // An external edit can prevent a coordinated save. In that case the
        // established grab mapping takes priority over either shortcut.
        for(auto action:{Menu,Debug,Gui,Toggle}) if(result.code[action]==result.code[Grab]) result.code[action]=0;
        return result;
    }
};
}
