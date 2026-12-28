#pragma once
#include "OceanTag.h"
#include <windows.h>
#include <bcrypt.h>
#include <nlohmann/json.hpp>
#include <array>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

#pragma comment(lib,"bcrypt.lib")

namespace physics_pro::water_library {
namespace fs=std::filesystem;
using Json=nlohmann::ordered_json;
inline constexpr char slot[]="fABsPhysicsPro-Water.zip";
inline constexpr size_t zipLimit=64*1024*1024;

inline void check(bool ok,char const* reason) {
    if(!ok) throw std::runtime_error(reason);
}
inline void plain(fs::path const& path) {
    auto flags=GetFileAttributesW(path.c_str());
    check(flags!=INVALID_FILE_ATTRIBUTES && !(flags&FILE_ATTRIBUTE_REPARSE_POINT),"Missing or linked location");
}
inline std::string read(fs::path const& path,size_t limit=65536) {
    plain(path);
    auto size=fs::file_size(path);
    check(size && size<=limit,"Invalid file size");
    std::string contents(static_cast<size_t>(size),'\0');
    std::ifstream input(path,std::ios::binary);
    check(bool(input.read(contents.data(),std::streamsize(size))) && input.peek()==EOF,"Incomplete read");
    return contents;
}
inline std::string digest(std::string const& data) {
    std::array<UCHAR,32> result{};
    check(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,
        reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())),ULONG(data.size()),
        result.data(),ULONG(result.size()))==0,"Cannot verify shader");
    std::string text;
    for(auto byte:result) {
        constexpr char hex[]="0123456789abcdef";
        text+=hex[byte>>4];
        text+=hex[byte&15];
    }
    return text;
}
inline fs::path zipName(std::string const& name) {
    check(!name.empty() && name.size()<=255 && name.find_first_of("\\/:*?\"<>|")==std::string::npos &&
          name.find('\0')==std::string::npos,"Invalid shader name");
    auto leaf=fs::path(std::u8string(name.begin(),name.end()));
    auto suffix=leaf.extension().string();
    check(!leaf.has_parent_path() && suffix.size()==4 && suffix[0]=='.' &&
          (suffix[1]=='z' || suffix[1]=='Z') && (suffix[2]=='i' || suffix[2]=='I') &&
          (suffix[3]=='p' || suffix[3]=='P'),"Expected a ZIP filename");
    return leaf;
}
// Only examine the selected ZIP's tail. A directly installed release pack
// needs neither a generated library nor its version-specific receipt.
inline bool tagged(fs::path const& path,ExportedOcean& pack) {
    plain(path);
    std::ifstream stream(path,std::ios::binary);
    char header[4]{};
    if(!stream.read(header,4) || std::string_view(header,4)!="PK\x03\x04") return false;
    return readOceanTag(stream,pack);
}
// Publish with a same-directory rename. Only replace the exact bytes read
// in this selection transaction. Never open an original pack for writing.
inline void publish(fs::path const& path,std::string const& data,std::string const& expected={}) {
    // Keep concurrent updates serialized, but never reuse or delete a file
    // left by a previous run. Windows releases the lock even on process exit.
    auto const leaf=fs::weakly_canonical(path).u8string();
    auto const suffix=digest(std::string(leaf.begin(),leaf.end()));
    auto const name=L"Local\\fABsPhysicsPro-water-"+std::wstring(suffix.begin(),suffix.end());
    struct Lock {
        HANDLE handle;
        bool owned{};
        ~Lock(){
            if(owned) ReleaseMutex(handle);
            if(handle) CloseHandle(handle);
        }
    } lock{CreateMutexW(nullptr,FALSE,name.c_str())};
    check(lock.handle!=nullptr,"Cannot lock shader selection");
    auto const result=WaitForSingleObject(lock.handle,0);
    lock.owned=result==WAIT_OBJECT_0 || result==WAIT_ABANDONED;
    check(lock.owned,"Shader selection is being updated");
    static std::atomic_uint64_t sequence{0};
    auto tmp=path;
    tmp+=L".fpp-staging-"+std::to_wstring(GetCurrentProcessId())+L"-"+
        std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(sequence.fetch_add(1,std::memory_order_relaxed));
    auto h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(h!=INVALID_HANDLE_VALUE,"Cannot stage selection");
    DWORD sent{};
    bool ok=WriteFile(h,data.data(),DWORD(data.size()),&sent,nullptr) && sent==data.size() && FlushFileBuffers(h);
    CloseHandle(h);
    try {
        check(ok,"Incomplete write");
        if(!expected.empty()) check(read(path,zipLimit)==expected,"Selection changed during preparation");
        check(MoveFileExW(tmp.c_str(),path.c_str(),expected.empty()?0:MOVEFILE_REPLACE_EXISTING)!=0,
              "Cannot publish selection");
    } catch(...) {
        DeleteFileW(tmp.c_str());
        throw;
    }
}

inline std::string selectPack(fs::path const& mod,std::string const& version) {
    auto library=mod/"water-library",arke=mod.parent_path()/"arke",packs=arke/"shaderpacks";
    auto index=library/"index.json",record=mod/"water-selection.json",config=arke/"config.json";
    if(!fs::exists(config) || (!fs::exists(index) && !fs::exists(record))) return {};
    for(auto const& dir:{mod,arke,packs}) plain(dir);
    if(Json::parse(read(arke/"manifest.json")).at("version")!="0.1.9") return "Unknown Arke version";
    auto raw=read(config);
    auto settings=Json::parse(raw);
    auto selected=settings.at("shaderpack").get<std::string>();
    if(selected.empty()) return {};
    auto target=packs/slot;
    auto active=selected==slot;
    if(!active) {
        ExportedOcean direct{};
        if(tagged(packs/zipName(selected),direct)) return {};
    }
    auto original=selected;
    std::string previous,receipt;
    if(fs::exists(target)) {
        if(!fs::exists(record)) return "Reserved filename already in use";
        receipt=read(record);
        auto saved=Json::parse(receipt);
        previous=read(target,zipLimit);
        // An interrupted update can leave the pack that the receipt replaces.
        auto const held=digest(previous);
        if(saved.at("sha256")!=held && saved.value("previous",std::string{})!=held)
            return "Managed shader was modified";
        if(active) original=saved.at("original").get<std::string>();
    } else if(active) return "Incomplete shader selection";
    else if(fs::exists(record)) {
        receipt=read(record);
        auto saved=Json::parse(receipt);
        // Only a pending first install can legitimately have no managed ZIP.
        if(saved.value("previous",std::string{"missing"})!="" ||
           saved.at("original")!=original) return "Incomplete shader selection";
    }
    auto source=packs/zipName(original);
    check(fs::is_regular_file(source) && (!fs::exists(target) || !fs::equivalent(source,target)),
          "Invalid original shader");
    auto restore=[&]() -> std::string {
        if(!active) return {};
        plain(source);
        settings.at("shaderpack")=original;
        publish(config,settings.dump(4)+"\n",raw);
        return "Restored original shader";
    };
    if(!fs::exists(index) || !settings.at("enabled").get<bool>()) return restore();
    plain(library);
    auto options=mod/"config"/"config.json";
    if(fs::exists(options) && !Json::parse(read(options)).value("oceanPhysics",true)) return restore();
    auto catalog=Json::parse(read(index));
    if(catalog.at("version")!=1 || catalog.at("build")!=version) {
        if(active) return restore();
        return "Incompatible water library. Rebuild the library for "+version;
    }
    if(!catalog.at("enabled").get<bool>()) return restore();
    auto const& profiles=catalog.at("profiles");
    auto match=profiles.find(digest(read(source,zipLimit)));
    if(match==profiles.end()) return restore();
    auto hash=match->get<std::string>();
    check(hash.size()==64 && hash.find_first_not_of("0123456789abcdef")==std::string::npos,
          "Invalid library entry");
    auto note=Json{{"original",original},{"sha256",hash}}.dump(4)+"\n";
    if(active && digest(previous)==hash) {
        if(receipt!=note) publish(record,note,receipt);
        return "Advanced water already selected";
    }
    auto data=read(library/(hash+".zip"),zipLimit);
    ExportedOcean ocean{};
    std::istringstream stream(data.substr(data.size()>256?data.size()-256:0));
    check(digest(data)==hash && data.starts_with("PK\x03\x04") && readOceanTag(stream,ocean) && ocean.fftSide,
          "Invalid advanced shader");
    if(data!=previous) {
        // Record the change first, so either pack is recognised after a crash.
        auto pending=Json{{"original",original},{"sha256",hash},
            {"previous",previous.empty()?std::string{}:digest(previous)}}.dump(4)+"\n";
        if(pending!=receipt) publish(record,pending,receipt);
        receipt=std::move(pending);
        publish(target,data,previous);
    }
    if(note!=receipt) publish(record,note,receipt);
    if(!active) {
        settings.at("shaderpack")=slot;
        publish(config,settings.dump(4)+"\n",raw);
    }
    return "Advanced water for "+original;
}
}
