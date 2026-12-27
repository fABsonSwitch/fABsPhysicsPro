// Local tool for block settings only. Never pass a running game's config as output.
#include "BlockDebrisConfig.h"
#include <iostream>

using namespace physics_pro::debris;
namespace cfg=physics_pro::debris::config;

int main(int argc,char** argv) try {
    std::string_view action=argc>1 ? argv[1] : "";
    if(action=="defaults" && argc==3) {
        auto value=cfg::defaults();
        (void)cfg::parse(value);
        auto path=cfg::Path(argv[2]);
        cfg::fresh(path);
        cfg::save(path/cfg::nativeName,value);
        std::cout<<"Created "<<(path/cfg::nativeName)<<'\n';
    } else if(action=="import" && argc==4) {
        cfg::importJava(argv[2],argv[3]);
        std::cout<<"Created "<<(cfg::Path(argv[3])/cfg::nativeName)<<'\n';
    } else if(action=="export" && argc==5) {
        cfg::exportJava(argv[2],argv[3],argv[4]);
        std::cout<<"Created Java settings in "<<cfg::Path(argv[4])<<'\n';
    } else if(action=="verify" && argc==3) {
        auto rules=cfg::load(argv[2]);
        std::cout<<"Block rules "<<rules.blocks.size()<<", animations "<<rules.animations.size()
                 <<", aliases "<<rules.aliases.size()<<", range "<<rules.settings.range<<'\n';
    } else {
        std::cerr<<"block-debris-config defaults NEW_DIRECTORY\n"
                   "block-debris-config import JAVA_CONFIG_DIRECTORY NEW_DIRECTORY\n"
                   "block-debris-config verify BLOCK_DEBRIS_JSON\n"
                   "block-debris-config export BLOCK_DEBRIS_JSON ORIGINAL_JAVA_CONFIG_DIRECTORY NEW_DIRECTORY\n";
        return 2;
    }
    return 0;
} catch(std::exception const& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
