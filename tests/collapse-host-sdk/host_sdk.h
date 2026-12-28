#pragma once
// Minimal stand-in for the SDK types used by BlockCollapseHost.cpp. It lets
// the unmodified production file run without a game or a server.
#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>
inline bool refuseUnhook=false;
inline std::function<void()> onDestroy,onDrop;
struct BlockPos {int x{},y{},z{};auto operator<=>(BlockPos const&) const=default;};
struct ActorRuntimeID {uint64_t rawID{};};
enum class BlockActorType {Undefined,Chest};
struct Material {bool mLiquid{};};
struct BlockType {
    bool mIsVanilla=true,container{};
    BlockActorType entity=BlockActorType::Undefined;
    bool isContainerBlock() const {return container;}
    BlockActorType getBlockEntityType() const {return entity;}
};
struct Random {};
struct ItemStack {};
struct Player;
struct BlockSource;
struct BlockChangeContext {};
enum class BlockDestroySound {Play};
enum class ResourceDropsCause {PlayerMining};
struct ResourceDropsContext {ResourceDropsCause cause;float a;ItemStack* item;BlockPos pos;int dim;BlockSource& region;};
struct Block {
    std::string name="minecraft:air";
    BlockType type;
    Material material;
    static inline unsigned drops=0;
    bool isAir() const {return name=="minecraft:air";}
    BlockType const& getBlockType() const {return type;}
    std::string const& getTypeName() const {return name;}
    Material const& getMaterial() const {return material;}
    void spawnResources(BlockSource&,BlockPos const&,Random&,ResourceDropsContext const&,Player*) const {++drops;if(onDrop) onDrop();}
};
struct BlockSource {
    std::map<BlockPos,Block> blocks;
    // Keep the last removed permutation alive until its drops are emitted.
    decltype(blocks)::node_type removed;
    Block air;
    std::function<bool(BlockPos const&)> permit=[](BlockPos const&){return true;};
    int getMinHeight() const {return -64;}
    int getMaxHeight() const {return 320;}
    bool hasChunksAt(BlockPos const&,int,bool) const {return true;}
    Block const& getBlock(BlockPos const& p) const {auto it=blocks.find(p);return it==blocks.end()?air:it->second;}
    Block const& getExtraBlock(BlockPos const&) const {return air;}
    Block const& getLiquidBlock(BlockPos const&) const {return air;}
    void* getBlockEntity(BlockPos const&) const {return nullptr;}
    bool checkBlockDestroyPermissions(Player&,BlockPos const& p,ItemStack const&,bool) const {return permit(p);}
};
struct Dimension {BlockSource source;BlockSource& getBlockSourceFromMainChunkSource() {return source;}};
struct Level {
    std::string id="world-a";
    bool client{};
    std::vector<Player*> players;
    unsigned destroyed{};
    Random random;
    bool isClientSide() const {return client;}
    std::string const& getLevelId() const {return id;}
    Random& getRandom() {return random;}
    Player* findPlayer(std::function<bool(Player const&)> f) {for(auto* p:players) if(f(*p)) return p;return nullptr;}
    bool destroyBlock(BlockSource& s,BlockPos const& p,bool,BlockChangeContext,BlockDestroySound) {
        ++destroyed;
        s.removed=s.blocks.extract(p);
        if(onDestroy) onDestroy();
        return !s.removed.empty();
    }
};
struct ItemInUse {std::unique_ptr<ItemStack> mItem;};
struct Player {
    Level* level{};
    Dimension* dimension{};
    int dim{};
    bool alive=true,spectator{},adventure{},op=true;
    ActorRuntimeID id{1};
    ItemStack stack;
    ItemInUse use;
    ItemInUse* mItemInUse=&use;
    bool isAlive() const {return alive;}
    bool isSpectator() const {return spectator;}
    bool isAdventure() const {return adventure;}
    bool isOperator() const {return op;}
    Level& getLevel() {return *level;}
    Dimension& getDimension() {return *dimension;}
    int getDimensionId() const {return dim;}
    ItemStack const& getSelectedItem() const {return stack;}
    ActorRuntimeID getRuntimeID() const {return id;}
};
struct GameMode {
    Player& mPlayer;
    explicit GameMode(Player& p):mPlayer(p) {}
    bool $destroyBlock(BlockPos const& p,unsigned char) {
        bool const ok=mPlayer.getDimension().source.blocks.erase(p)>0;
        if(onDestroy) onDestroy();
        return ok;
    }
};
namespace ll::memory {enum class HookPriority {Normal};}
inline int hooks=0;
#define LL_TYPE_INSTANCE_HOOK(NAME,PRIORITY,TYPE,TARGET,RET,...) \
struct NAME:TYPE { \
    using TYPE::TYPE; \
    template<class... A> RET origin(A&&... a) {return (this->*(TARGET))(a...);} \
    static int hook() {return hooks++;} \
    static bool unhook() {if(refuseUnhook) return false;--hooks;return true;} \
    RET detour(__VA_ARGS__); \
}; \
RET NAME::detour(__VA_ARGS__)
namespace ll::event {
struct Listener {std::function<void(void*)> call;std::string type;};
using ListenerPtr=std::shared_ptr<Listener>;
struct ServerLevelTickEvent {Level& l;Level& level() {return l;}};
struct ServerStoppingEvent {};
struct EventBus {
    std::vector<ListenerPtr> list;
    static EventBus& getInstance() {static EventBus b;return b;}
    template<class E,class F> ListenerPtr emplaceListener(F f) {
        list.push_back(std::make_shared<Listener>(Listener{[f](void* e){f(*static_cast<E*>(e));},typeid(E).name()}));
        return list.back();
    }
    bool removeListener(ListenerPtr const& p) {return std::erase(list,p)>0;}
    bool hasListener(ListenerPtr const& p) const {for(auto& x:list) if(x==p) return true;return false;}
    template<class E> void publish(E e) {auto copy=list;for(auto& x:copy) if(x->type==typeid(E).name()) x->call(&e);}
};
}
namespace ll::mod {
struct Logger {template<class... A> void info(A&&...) {} template<class... A> void warn(A&&...) {++warnings;} unsigned warnings{};};
struct NativeMod {
    Logger log;
    std::filesystem::path dir;
    static NativeMod* current() {static NativeMod m;return &m;}
    Logger& getLogger() {return log;}
    std::filesystem::path getConfigDir() const {return dir;}
};
}
