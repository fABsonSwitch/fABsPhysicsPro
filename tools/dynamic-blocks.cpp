#include "DynamicBlockConfig.h"
#include <iostream>
namespace db=physics_pro::dynamic_blocks;
namespace cfg=db::config;

int main(int argc,char** argv) try {
    std::string_view const cmd=argc>1?argv[1]:"";
    if(cmd=="defaults" && argc==3) cfg::saveNew(db::defaults(),argv[2]);
    else if(cmd=="import" && argc==4) cfg::importJava(argv[2],argv[3]);
    else if(cmd=="export" && argc==5) cfg::exportJava(argv[2],argv[3],argv[4]);
    else if(cmd=="verify" && argc==3) {
        auto draft=cfg::load(argv[2]);
        db::Catalog catalog;
        catalog.apply(draft);
        std::cout<<draft.rows.size()<<" mappings, "<<catalog.size()<<" resolved entries, "
                 <<catalog.shadowedLinks()<<" reverse-link replacements, range "<<catalog.global().range
                 <<", budget "<<catalog.global().maxLoadedDynamicBlocks<<'\n';
    } else {
        std::cerr<<"dynamic-blocks defaults NEW_DIRECTORY\n"
                   "dynamic-blocks import JAVA_CONFIG_DIRECTORY NEW_DIRECTORY\n"
                   "dynamic-blocks verify DYNAMIC_BLOCKS_JSON\n"
                   "dynamic-blocks export DYNAMIC_BLOCKS_JSON ORIGINAL_JAVA_CONFIG_DIRECTORY NEW_DIRECTORY\n";
        return 2;
    }
    return 0;
} catch(std::exception const& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
