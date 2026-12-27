#include "ClothAssignments.h"
#include <cassert>
#include <cstdio>
#include <fstream>
namespace a=physics_pro::cloth::assignments;
namespace c=physics_pro::cloth;
int main(int argc,char** argv) {
    a::Catalog catalog;
    assert(catalog["hood"].read(a::Json::parse(R"({"category":"Head","parts":["head"],"hideParts":["hat"],"hideArmor":["head"],"specialTexture":"minecraft:playerskin"})")));
    assert(catalog["robe"].read(a::Json::parse(R"({"category":"Body","parts":["body"],"breaks":["Back"],"dynamic":false})")));
    assert(catalog["cloak"].read(a::Json::parse(R"({"category":"Back","parts":["body"],"ignoreParts":["hat"]})")));
    assert(catalog["suit"].read(a::Json::parse(R"({"category":"Body","parts":["body"],"breaks":["all"]})")));
    assert(catalog["wings"].read(a::Json::parse(R"({"category":"Elytra","parts":["body"]})")));
    assert(!catalog["wings"].read(a::Json::parse(R"({"parts":4})")));
    assert(a::textureSource(catalog.at("hood"))==a::TextureSource::PlayerSkin);
    assert(a::textureSource(catalog.at("robe"))==a::TextureSource::Own);
    a::Rules other;
    other.specialTexture="other:unknown";
    assert(a::textureSource(other)==a::TextureSource::Unsupported);
    assert(a::textureV(a::TextureSource::Own,.25)==.75);
    assert(a::textureV(a::TextureSource::PlayerSkin,.25)==.25);
    assert(a::textureV(a::TextureSource::PlayerSkin,1.5)==1.);
    assert(a::textureV(a::TextureSource::Own,1.5)==0.);
    a::Book book;
    assert(book.read(a::Json::parse(R"({"entityCustomizations":{"minecraft:player":{"head":["hood","hood"]},"physicsmod:player:Alex":{"body":["robe"]},"minecraft:sheep":{"head":["hood"]},"user-id":{"body":["unknown"]}},"version":"x"})")));
    a::Actor remote{"","minecraft:player","Alex",false};
    assert(book.resolve(remote)->at("body")[0]=="robe");
    remote.local=true;
    assert(!book.resolve(remote));
    remote.uuid="user-id";
    assert(book.resolve(remote)->at("body")[0]=="unknown");
    remote={};
    assert(book.resolve(remote)->at("head").size()==1);
    assert(book.resolve({"","minecraft:sheep","",false})->at("head")[0]=="hood");
    a::Book copy;
    assert(copy.read(book.json()) && copy.json()==book.json());
    assert(!copy.read(a::Json::parse(R"({"entityCustomizations":{"bad":{"head":[false]}}})")));
    assert(copy.json()==book.json());
    auto key="physicsmod:yourself";
    a::Actor self{"","minecraft:player","Alex",true};
    assert(!book.add(key,"body","hood",catalog));
    assert(book.add(key,"head","hood",catalog));
    assert(book.setCategory(key,"Body","robe",catalog));
    assert(book.setCategory(key,"Back","cloak",catalog)); // reverse exclusion
    assert(book.resolve(self)->at("body").size()==1);
    auto plan=book.plan(self,catalog,{}, {}, {},{"head"});
    assert(plan.layers.size()==2 && plan.cape==c::Route::AssignedBack);
    assert(a::contains(plan.hideParts,"hat") && a::contains(plan.hideArmor,"head"));
    c::Visibility v;
    v.forceArmor=true;
    plan=book.plan(self,catalog,v,{}, {},{"head"});
    assert(plan.layers.size()==1 && plan.hideArmor.empty() && plan.hideParts.empty());
    assert(book.setCategory(key,"Elytra","wings",catalog));
    v.hasElytra=true;
    assert(book.plan(self,catalog,v,{}, {},{"head"}).layers.empty());
    v.forceArmor=false;
    plan=book.plan(self,catalog,v,{}, {49,0,0});
    assert(plan.cape==c::Route::AssignedElytra && plan.layers.size()==2);
    assert(plan.layers[0].name=="wings" && !plan.layers[0].dynamic);
    assert(book.setCategory(key,"Body","suit",catalog));
    assert(book.resolve(self)->size()==1 && book.resolve(self)->at("body").size()==1);
    assert(book.setCategory(key,"Body","",catalog) && !book.resolve(self));
    int loaded=0,overlays=0;
    for(int i=1;i<argc;++i) {
        std::ifstream input(argv[i]);
        auto j=a::Json::parse(input);
        a::Wearable w;
        if(!w.read(j)) {std::printf("Piece import failed at index %d\n",i);return 1;}
        assert(w.cloth->nodes().size()>2 && w.cloth->faces().size());
        c::Simulation sim;
        assert(sim.initialize(w.cloth,{}) && sim.step({}));
        overlays+=bool(w.player);
        ++loaded;
    }
    std::printf("Cloth assignment rules passed. %d optional pieces simulated, %d player overlays.\n",loaded,overlays);
}
