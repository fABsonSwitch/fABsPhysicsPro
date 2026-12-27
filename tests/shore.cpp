#include "BoatWater.h"
#include "OceanCell.h"
#include "BoatRegistry.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <thread>
#include <vector>
using namespace physics_pro;

void checkClearance() {
    auto column = [](int depth, int ceiling) {
        return clearDepth(0, 0, 0, [&](int, int y, int) {
            if (y > 0) return y < ceiling ? Cell::Air : Cell::Other;
            return -y < depth ? Cell::StillWater : Cell::Other;
        });
    };
    assert(column(0, 32) == 0 && column(20, 1) == 0);
    assert(column(2, 32) == 2 && column(32, 6) == 6 && column(64, 64) == 32);
    assert(textureWeight(0,0,[](int,int) {return 32;}) == 239.f/255.f);
    assert(textureWeight(0,0,[](int,int) {return 2;}) == 0.f);
    auto shore = [](int x,int){return x < 0 ? 32 : 0;};
    assert(textureWeight(-3,0,shore) == 7.f/255.f);
    assert(std::abs(surfaceWeight(-3.5,0.75,shore) - 11.f/255.f) < 1e-6);
}

// Independent two-axis grid sweep against the ring-based distance query.
void checkGrid() {
    constexpr int side = 80;
    std::mt19937 rng(123);
    for (int trial=0; trial<10; ++trial) {
        int cells[side][side], solid[side][side], shallow[side][side];
        for (int x=0; x<side; ++x)
            for (int z=0; z<side; ++z) {
                int const depth = rng()%20 == 0 ? int(rng()%32) : 32;
                cells[x][z] = depth;
                solid[x][z] = !depth ? 33 : 0;
                shallow[x][z] = 32 - std::max(0, depth-1);
            }
        auto sweep = [&](auto& field, int boundary) {
            for (int axis : {0,1}) for (int i=0; i<side; ++i) {
                auto cell = [&](int j) -> int& { return axis ? field[i][j] : field[j][i]; };
                cell(0) = std::max(cell(0), boundary);
                cell(side-1) = std::max(cell(side-1), boundary);
                for (int j=1; j<side; ++j) cell(j) = std::max(cell(j),cell(j-1)-1);
                for (int j=side-2; j>=0; --j) cell(j) = std::max(cell(j),cell(j+1)-1);
            }
        };
        sweep(solid, 32);
        sweep(shallow, 31);
        for (int x=32; x<48; ++x) for (int z=32; z<48; ++z) {
            int encoded = 255 - std::clamp(8 * (1+std::max(solid[x][z],shallow[x][z])),0,255);
            assert(textureWeight(x,z,[&](int a,int b){return cells[a][b];}) == float(encoded)/255.f);
        }
    }
}

void checkHeave() {
    BoatHeave boat;
    auto burst = boat.step(0.5);
    assert(!burst.count && !boat.airborne && std::abs(boat.velocity - 0.1446) < 1e-12);
    boat.step(-0.5);
    assert(boat.airborne);
    boat = {-0.25,-0.2,true};
    burst = boat.step(-0.25);
    assert(!boat.airborne && burst.count == 80);
    boat = {0.,-0.6,true};
    burst = boat.step(0.);
    assert(burst.count == 150 && burst.strength == 1.);
    std::vector<Splash> particles;
    emitImpact({0,0,0}, burst, 1., {0.1,0.,-0.2}, []{return 0.5;}, [&](Splash p){particles.push_back(p);});
    assert(particles.size() == 150 && particles[0].position.x < -0.8);
    assert(std::abs(particles[0].velocity.z + 0.2) < 1e-10);
}

void checkCache() {
    auto cache = std::make_unique<WaterCache>();
    int reads = 0;
    auto read = [&](int,int,int){++reads; return 32;};
    cache->beginTick();
    for (int i=0; i<100; ++i)
        assert(cache->depth(i,62,0,read) == (i<WaterCache::maxColumns ? 32 : 0));
    assert(reads == WaterCache::maxColumns);
    assert(cache->depth(0,62,0,read) == 32 && reads == WaterCache::maxColumns);
    for (int i=0; i<WaterCache::refreshTicks; ++i) cache->beginTick();
    assert(cache->depth(0,62,0,read) == 32 && reads == WaterCache::maxColumns+1);
    assert(cache->depth(0,63,0,read) == 32 && reads == WaterCache::maxColumns+2);
    for(int i=2;i<WaterCache::maxColumns;++i) cache->depth(i,62,1,read);
    assert(cache->depth(1,62,0,read)==32);
    assert(cache->depth(129,62,0,read)==0);
    assert(cache->depth(1,63,0,read)==0);
    assert(reads==WaterCache::maxColumns*2);
    cache->beginTick();
    assert(cache->depth(1,62,0,[](int,int,int){return 4;})==4);
}

void checkBoat() {
    enableBoats();
    auto api = fABsPhysicsPro_GetWaveApi(1);
    assert(api);
    auto poses = fABsPhysicsPro_GetBoatPoseApi(1);
    assert(poses && poses->size == sizeof(*poses));
    FppBoatPoseV1 previous{};
    BoatWater ocean;
    int air=0, moving=0, impacts=0;
    auto before = std::chrono::steady_clock::now();
    for (int i=0; i<400; ++i) {
        ocean.begin(1,api,1,1);
        WakeInput boat{{0.25,62.9,i*0.25},{0.25,62.9,i*0.25-0.25},{0,0,0.25},{0,0,1},0,0,true,false};
        int reads=0;
        auto burst = ocean.update(1,boat,62,[&](int,int,int){++reads; return 32;});
        assert(reads <= WaterCache::maxColumns && std::isfinite(boat.surfaceOffset));
        if (boat.inPhysicsAir) ++air;
        if (boat.surfaceOffset != 0.) ++moving;
        if (burst.count) ++impacts;
        int splashes=0;
        emitWake(boat, []{return 0.;}, [&](Splash){++splashes;});
        assert(splashes == (boat.inPhysicsAir ? 0 : 18));
        ocean.finish();
        FppBoatPoseV1 current{}, mid{}, start{};
        assert(poses->read(1, 1, &current) && poses->read(1, 0.5f, &mid) && poses->read(1, 0, &start));
        assert(current.airborne == uint32_t(boat.inPhysicsAir));
        assert(std::abs(start.y_offset-previous.y_offset) < 1e-9);
        assert(std::abs(mid.roll-(previous.roll+current.roll)/2.) < 1e-9);
        assert(std::abs(mid.pitch-(previous.pitch+current.pitch)/2.) < 1e-9);
        previous = current;
    }
    auto elapsed = std::chrono::steady_clock::now() - before;
    assert(air > 0 && moving > 0 && impacts > 0);
    assert(previous.roll != 0. && previous.pitch != 0.);
    std::printf("400 synthetic deep-water boat ticks, %d airborne, %d moving wakes, %d impacts, %.2f ms.\n",
                air, moving, impacts, std::chrono::duration<double,std::milli>(elapsed).count());
    ocean.begin(2,api,0,0);
    WakeInput flat{{0,62.9,0},{0,62.9,-1},{0,0,1},{0,0,1},0,0,true,false};
    auto none = ocean.update(1,flat,62,[](int,int,int){return 1;});
    assert(!none.count && !flat.inPhysicsAir && !flat.surfaceOffset);
    flat.forward.z = std::numeric_limits<double>::quiet_NaN();
    int reads=0;
    auto invalid = ocean.update(1,flat,62,[&](int,int,int){++reads; return 32;});
    assert(!invalid.count && !reads);
    ocean.finish();
    ocean.begin(2,api,0,0);
    ocean.finish();
    assert(!poses->read(1, 1, &previous));
    disableBoats();
}

void checkPoses() {
    static_assert(sizeof(FppBoatPoseV1) == 40 && sizeof(FppBoatPoseApiV1) == 16);
    assert(!fABsPhysicsPro_GetBoatPoseApi(1));
    enableBoats();
    auto poses = fABsPhysicsPro_GetBoatPoseApi(1);
    assert(poses && !fABsPhysicsPro_GetBoatPoseApi(2));
    Tilt roll;
    roll.step(0.5,false);
    assert(std::abs(roll.angle - 0.06) < 1e-10);
    auto falling = roll;
    roll.step(1.,true);
    falling.step(-1.,true);
    assert(roll.angle == falling.angle && roll.velocity < 0.06 && roll.velocity > 0.);
    Tilt limit{std::numbers::pi,0.4};
    limit.step(0.,false);
    assert(limit.velocity == 0.);
    std::vector<PoseFrame> frame{{21,{}, {2.,-1.,0.6,0.1,1,0}}, {8,{}, {4.,0.,0.,0.,0,0}}};
    publishPoses(frame);
    FppBoatPoseV1 pose{};
    assert(poses->read(21,0.5,&pose));
    assert(pose.y_offset == 1. && pose.roll == -0.5 && pose.pitch == 0.3 && pose.airborne == 1);
    assert(!poses->read(0,1,&pose) && !poses->read(44,1,&pose) && !poses->read(21,1,nullptr));
    assert(!poses->read(21,-1,&pose) && !poses->read(21,2,&pose));
    assert(!poses->read(21,std::numeric_limits<float>::quiet_NaN(),&pose) && pose.y_offset == 1.);
    std::thread consumer([&] {
        for (int i=0; i<2000; ++i) {
            FppBoatPoseV1 output{};
            assert(poses->read(8,1,&output));
            assert(output.y_offset == 4. || output.y_offset == 5.);
        }
    });
    for (int i=0; i<2000; ++i) {
        frame = {{8,{}, {4.+(i%2),0.,0.,0.,0,0}}};
        publishPoses(frame);
    }
    consumer.join();
    clearPoses();
    assert(!poses->read(8,1,&pose));
    disableBoats();
}

void checkPlantDepth() {
    enum class Kind { Air, Water, Other };
    struct Block {
        struct Material { Kind mType; bool mSolid, mLiquid; } material;
        std::string_view name;
        int data=0;
        Material const& getMaterial() const {return material;}
        std::string_view getTypeName() const {return name;}
        int getData() const {return data;}
    };
    Block const air{{Kind::Air,false,false},"air"}, water{{Kind::Water,false,true},"water"},
        kelp{{Kind::Other,false,false},"minecraft:kelp"}, rock{{Kind::Other,true,false},"stone"},
        lily{{Kind::Other,false,false},"minecraft:waterlily"}, flow{{Kind::Water,false,true},"water",3};
    int calls=0;
    auto read=[&](Block const& b,Block const& layer) {
        return ocean::level<Kind>(b,[&]() -> Block const& {++calls;return layer;});
    };
    assert(read(air,air)==0 && read(water,air)==8 && read(rock,water)<0);
    assert(read(lily,air)<0 && read(flow,air)==5 && calls==0);
    assert(read(kelp,water)==8 && read(kelp,air)==0 && read(kelp,flow)==5 && calls==3);
    auto depth=[&](Block const& plant) {
        return clearDepth(0,62,0,[&](int,int y,int) {
            if(y>62) return Cell::Air;
            int v=read(y==61?plant:y>38?water:rock,water);
            return v==8?Cell::StillWater:Cell::Other;
        });
    };
    assert(depth(kelp)==24 && depth(rock)==1);
    assert(clearDepth(0,62,0,[](int,int y,int) {
        return y>62?Cell::Air:y==62?Cell::StillWater:y>59?Cell::Flowing:Cell::Other;
    })==3);
}

int main() {
    checkPlantDepth();
    {
        enableBoats();
        auto const* waves = fABsPhysicsPro_GetWaveApi(1);
        assert(waves);
        BoatWater empty;
        for (int i=0; i<200; ++i) {
            empty.begin(1, waves, 0, 0);
            empty.anchorAt(608.5,-3551.5);
            empty.finish();
        }
        assert(empty.waveState().ocean_time > 9. && empty.waveState().ocean_time < 9.1);
        empty.begin(2, waves, 0, 0);
        assert(empty.waveState().ocean_time < 0.06);
        ExportedOcean pack{true,608,-3552};
        for(int t : {0,1,79225,79226,79227})
            empty.begin(3,waves,0,0,pack,t);
        assert(std::abs(empty.waveState().ocean_time-7227.*0.045)<1.e-7);
        double const paused=empty.waveState().ocean_time;
        for(int n=0;n<1000;++n) empty.begin(3,waves,0,0,pack,79227);
        assert(empty.waveState().ocean_time==paused);
        empty.begin(3,waves,0,0,pack,102000);
        assert(std::abs(empty.waveState().ocean_time-paused-0.045)<1.e-7);
        assert(SurfaceClock::elapsed(0,23999)==1);
        assert(SurfaceClock::elapsed(2,23999)==3);
        assert(SurfaceClock::elapsed(10,100)==1);
        disableBoats();
    }
    checkClearance();
    checkGrid();
    checkHeave();
    checkCache();
    checkPoses();
    checkBoat();
    std::puts("Passed 2560 shore comparisons, heave, pose interpolation, concurrent pose reads and wake checks.");
}
